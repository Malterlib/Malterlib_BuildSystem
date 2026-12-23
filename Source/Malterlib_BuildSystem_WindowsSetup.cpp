// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_Repository.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Encoding/Base64>
#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Web/HTTP/URL>
#include <Mib/Web/HttpClient>

namespace NMib::NBuildSystem
{
	using namespace NRepository;

	namespace
	{
		constexpr umint gc_nConcurrentPackages = 4;
		constexpr fp64 gc_DownloadStallTimeout = 60.0;

		enum class EPackageSource
		{
			mc_NuGet
			, mc_VisualStudio
		};

		enum class EPackageHash
		{
			mc_SHA256Hex
			, mc_SHA512Base64
		};

		struct CPackagePath
		{
			CStr m_From;
			CStr m_To;
		};

		struct CPackage
		{
			CStr f_Description() const;
			CEJsonSorted f_InstalledState() const;

			CStr m_Name;
			CStr m_Version;
			CStr m_URL;
			CStr m_Hash;
			CEJsonSorted m_PathsJson;
			TCVector<CPackagePath> m_Paths;
			uint64 m_nBytes = 0;
			EPackageSource m_Source = EPackageSource::mc_NuGet;
			EPackageHash m_HashType = EPackageHash::mc_SHA512Base64;
		};

		CStr CPackage::f_Description() const
		{
			return "{} {} ({} MB)"_f << m_Name << m_Version << ((m_nBytes + 999'999) / 1'000'000);
		}

		// What the state file records for an installed package. Another version, hash or mapping installs it again.
		CEJsonSorted CPackage::f_InstalledState() const
		{
			return CEJsonSorted{"Version"_= m_Version, "Hash"_= m_Hash, "Paths"_= m_PathsJson};
		}

		struct CSetupState
		{
			TCActor<CHttpClientActor> m_HttpClient;
			TCFunction<void (CStr const &_Output, bool _bError)> m_fOutput;
			CStr m_Root;
			CStr m_TempDirectory;
			CStr m_StateFile;
			CEJsonSorted m_State;
			TCVector<CPackage> m_Packages;
			umint m_iNextPackage = 0;
			TCSharedPointer<TCAtomic<bool>> m_pCancelled;
		};

		// Paths in the packages and the build files become paths in the root, so they have to stay inside it.
		bool fg_IsSafeRelativePath(CStr const &_Path)
		{
			if (_Path.f_IsEmpty() || _Path.f_StartsWith("/") || _Path.f_Find("\\") >= 0 || _Path.f_Find(":") >= 0)
				return false;

			for (auto &Component : _Path.f_Split("/"))
			{
				if (Component.f_IsEmpty() || Component == "." || Component == "..")
					return false;
			}

			return true;
		}

		TCFuture<CStr> fg_DownloadString(TCSharedPointer<CSetupState> _pState, CStr _URL)
		{
			if (_URL.f_StartsWith("file://"))
			{
				co_return co_await
					(
						g_Dispatch(fg_BlockingActor()) / [File = _URL.f_Extract(7)]() -> CStr
						{
							return CFile::fs_ReadStringFromFile(File, true);
						}
						% ("Failed to read '{}'"_f << _URL)
					)
				;
			}

			CHttpClientActor::CRequest Request;
			Request.m_URL = _URL;
			Request.m_bFollowRedirects = true;

			auto Result = co_await (_pState->m_HttpClient(&CHttpClientActor::f_SendRequest, fg_Move(Request)) % ("Failed to download '{}'"_f << _URL));
			if (Result.m_StatusCode != 200)
				co_return DMibErrorInstance("Failed to download '{}': {} {}"_f << _URL << Result.m_StatusCode << Result.m_StatusMessage);

			co_return fg_Move(Result.m_Body);
		}

		TCFuture<CEJsonSorted> fg_DownloadJson(TCSharedPointer<CSetupState> _pState, CStr _URL)
		{
			if (_pState->m_pCancelled->f_Load())
				co_return DMibErrorInstance("Aborted");

			CStr Contents = co_await fg_DownloadString(_pState, _URL);

			auto CaptureScope = co_await (g_CaptureExceptions % ("Failed to parse '{}'"_f << _URL));

			co_return CEJsonSorted::fs_FromString(Contents.f_RemovePrefix("\xEF\xBB\xBF"), _URL);
		}

		TCFuture<void> fg_DownloadFile(TCSharedPointer<CSetupState> _pState, CStr _URL, CStr _File)
		{
			if (_URL.f_StartsWith("file://"))
			{
				co_await
					(
						g_Dispatch(fg_BlockingActor())
						/ [File = _URL.f_Extract(7), _File]()
						{
							CFile::fs_CopyFile(File, _File);
						}
						% ("Failed to copy '{}'"_f << _URL)
					)
				;

				co_return {};
			}

			TCSharedPointer<CFile> pFile = fg_Construct();
			co_await
				(
					g_Dispatch(fg_BlockingActor()) / [pFile, _File]()
					{
						pFile->f_Open(_File, EFileOpen_Write | EFileOpen_ShareAll);
					}
				)
			;

			CHttpClientActor::CRequest Request;
			Request.m_URL = _URL;
			Request.m_bFollowRedirects = true;
			Request.f_AsyncReceive().m_fWrite = g_ActorFunctor / [pFile, pCancelled = _pState->m_pCancelled](CByteVector _Data) -> TCFuture<void>
				{
					if (pCancelled->f_Load())
						co_return DMibErrorInstance("Aborted");

					co_await
						(
							g_Dispatch(fg_BlockingActor()) / [pFile, _Data]()
							{
								pFile->f_Write(_Data.f_GetArray(), _Data.f_GetLen());
							}
						)
					;

					co_return {};
				}
			;

			auto Result = co_await (_pState->m_HttpClient(&CHttpClientActor::f_SendRequest, fg_Move(Request)) % ("Failed to download '{}'"_f << _URL));

			co_await
				(
					g_Dispatch(fg_BlockingActor()) / [pFile]()
					{
						pFile->f_Close();
					}
				)
			;

			if (Result.m_StatusCode != 200)
				co_return DMibErrorInstance("Failed to download '{}': {} {}"_f << _URL << Result.m_StatusCode << Result.m_StatusMessage);

			co_return {};
		}

		void fg_VerifyHash(CPackage const &_Package, CStr const &_File)
		{
			CStr Hash;
			CStr Expected = _Package.m_Hash;
			if (_Package.m_HashType == EPackageHash::mc_SHA256Hex)
			{
				Hash = CFile::fs_GetFileChecksum_SHA256(_File).f_GetString().f_LowerCase();
				Expected = Expected.f_LowerCase();
			}
			else
			{
				auto Digest = CFile::fs_GetFileChecksum_SHA512(_File);
				Hash = fg_Base64Encode(CByteVector(Digest.f_GetData(), Digest.mc_Size));
			}

			if (Hash != Expected)
				DMibError("The download of {} {} has the hash {} instead of {}"_f << _Package.m_Name << _Package.m_Version << Hash << Expected);
		}

		// Moves the files of an extracted package to the root. Both package formats percent-encode the names in their archive.
		void fg_PlaceFiles(CPackage const &_Package, CStr const &_Extracted, CStr const &_Root)
		{
			TCSet<umint> UsedMappings;

			CFile::CFindFilesOptions FindOptions(_Extracted / "*", true);
			FindOptions.m_AttribMask = EFileAttrib_File;

			for (auto &File : CFile::fs_FindFiles(FindOptions))
			{
				if (File.m_Attribs & EFileAttrib_Link)
					DMibError("The package {} {} has a link: {}"_f << _Package.m_Name << _Package.m_Version << File.m_Path);

				CStr Encoded = CFile::fs_MakePathRelative(File.m_Path, _Extracted);
				CStr Path;
				if (!NWeb::NHTTP::CUrl::fs_PercentDecode(Path, Encoded) || !fg_IsSafeRelativePath(Path))
					DMibError("The package {} {} has a file with an invalid name: {}"_f << _Package.m_Name << _Package.m_Version << Encoded);

				for (umint iMapping = 0; iMapping < _Package.m_Paths.f_GetLen(); ++iMapping)
				{
					auto &Mapping = _Package.m_Paths[iMapping];
					CStr From = Mapping.m_From + "/";
					if (!Path.f_StartsWithNoCase(From))
						continue;

					CStr Destination = _Root / Mapping.m_To / Path.f_Extract(From.f_GetLen());
					CFile::fs_CreateDirectoryForFile(Destination);
					if (CFile::fs_FileExists(Destination, EFileAttrib_File))
						CFile::fs_AtomicReplaceFile(File.m_Path, Destination);
					else
						CFile::fs_RenameFile(File.m_Path, Destination);

					UsedMappings[iMapping];
					break;
				}
			}

			for (umint iMapping = 0; iMapping < _Package.m_Paths.f_GetLen(); ++iMapping)
			{
				if (!UsedMappings.f_FindEqual(iMapping))
					DMibError("The package {} {} has no files in '{}'"_f << _Package.m_Name << _Package.m_Version << _Package.m_Paths[iMapping].m_From);
			}
		}

		void fg_WriteState(CSetupState const &_State)
		{
			CStr TempFile = _State.m_TempDirectory / "State.json";
			{
				CStr Contents = _State.m_State.f_ToString();
				CFile File(TempFile, EFileOpen_Write | EFileOpen_ShareAll);
				File.f_Write(Contents.f_GetStr(), Contents.f_GetLen());
				File.f_Close(); // The destructor doesn't report errors, such as a full disk
			}

			if (CFile::fs_FileExists(_State.m_StateFile, EFileAttrib_File))
				CFile::fs_AtomicReplaceFile(TempFile, _State.m_StateFile);
			else
				CFile::fs_RenameFile(TempFile, _State.m_StateFile);
		}

		TCFuture<void> fg_InstallPackage(TCSharedPointer<CSetupState> _pState, umint _iPackage)
		{
			co_await ECoroutineFlag_CaptureMalterlibExceptions;

			auto &State = *_pState;
			CPackage Package = State.m_Packages[_iPackage];
			CStr Archive = State.m_TempDirectory / CStr("{}.zip"_f << _iPackage);
			CStr Extracted = State.m_TempDirectory / CStr("{}"_f << _iPackage);

			State.m_fOutput("Downloading {}\n"_f << Package.f_Description(), false);
			co_await fg_DownloadFile(_pState, Package.m_URL, Archive);

			co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Package, Archive, Extracted]()
					{
						fg_VerifyHash(Package, Archive);
						CFile::fs_CreateDirectory(Extracted);
					}
				)
			;

			if (State.m_pCancelled->f_Load())
				co_return DMibErrorInstance("Aborted");

			// With -m the files get the time of the installation, so that builds notice those of an update, which can have older times
			co_await (fg_LaunchBsdTar({"-xmf", Archive, "-C", Extracted}, State.m_TempDirectory) % ("Failed to extract {} {}"_f << Package.m_Name << Package.m_Version));

			co_await
				(
					g_Dispatch(fg_BlockingActor()) / [Package, Archive, Extracted, Root = State.m_Root]()
					{
						fg_PlaceFiles(Package, Extracted, Root);
						CFile::fs_DeleteDirectoryRecursive(Extracted, true);
						CFile::fs_DeleteFile(Archive);
					}
				)
			;

			// Recorded once all files are in place, so that an interrupted setup installs the package again
			State.m_State["Packages"][Package.m_Name] = Package.f_InstalledState();
			fg_WriteState(State);
			State.m_fOutput("Installed {} {}\n"_f << Package.m_Name << Package.m_Version, false);

			co_return {};
		}

		TCFuture<void> fg_InstallPackages(TCSharedPointer<CSetupState> _pState)
		{
			while (_pState->m_iNextPackage < _pState->m_Packages.f_GetLen() && !_pState->m_pCancelled->f_Load())
			{
				auto Result = co_await fg_InstallPackage(_pState, _pState->m_iNextPackage++).f_Wrap();
				if (!Result)
				{
					// The packages being installed finish, but no other is started
					_pState->m_iNextPackage = _pState->m_Packages.f_GetLen();
					co_return Result.f_GetException();
				}
			}

			co_return {};
		}

		TCFuture<void> fg_ResolveNuGetPackages(TCSharedPointer<CSetupState> _pState, CStr _Source)
		{
			auto Index = co_await fg_DownloadJson(_pState, _Source);

			CStr PackageBase;
			CStr RegistrationBase;
			{
				auto CaptureScope = co_await (g_CaptureExceptions % ("Unexpected contents of '{}'"_f << _Source));
				for (auto &Resource : Index["resources"].f_Array())
				{
					CStr Type = Resource["@type"].f_String();
					if (Type == "PackageBaseAddress/3.0.0")
						PackageBase = Resource["@id"].f_String().f_TrimRight("/");
					else if (Type == "RegistrationsBaseUrl")
						RegistrationBase = Resource["@id"].f_String().f_TrimRight("/");
				}
			}

			if (PackageBase.f_IsEmpty() || RegistrationBase.f_IsEmpty())
				co_return DMibErrorInstance("The NuGet source '{}' has no package base address or registrations"_f << _Source);

			for (umint iPackage = 0; iPackage < _pState->m_Packages.f_GetLen(); ++iPackage)
			{
				if (_pState->m_Packages[iPackage].m_Source != EPackageSource::mc_NuGet)
					continue;

				CStr ID = _pState->m_Packages[iPackage].m_Name.f_LowerCase();
				CStr Version = _pState->m_Packages[iPackage].m_Version.f_LowerCase();

				CStr LeafURL = "{}/{}/{}.json"_f << RegistrationBase << ID << Version;
				auto Leaf = co_await fg_DownloadJson(_pState, LeafURL);

				CStr CatalogURL;
				{
					auto CaptureScope = co_await (g_CaptureExceptions % ("Unexpected contents of '{}'"_f << LeafURL));
					CatalogURL = Leaf["catalogEntry"].f_String();
				}

				auto Catalog = co_await fg_DownloadJson(_pState, CatalogURL);

				auto CaptureScope = co_await (g_CaptureExceptions % ("Unexpected contents of '{}'"_f << CatalogURL));
				if (Catalog["packageHashAlgorithm"].f_String() != "SHA512")
					DMibError("Unsupported hash algorithm: {}"_f << Catalog["packageHashAlgorithm"].f_String());

				auto &Package = _pState->m_Packages[iPackage];
				Package.m_URL = "{}/{}/{}/{}.{}.nupkg"_f << PackageBase << ID << Version << ID << Version;
				Package.m_Hash = Catalog["packageHash"].f_String();
				Package.m_HashType = EPackageHash::mc_SHA512Base64;
				Package.m_nBytes = uint64(Catalog["packageSize"].f_Integer());
			}

			co_return {};
		}

		TCFuture<void> fg_ResolveVisualStudioPackages(TCSharedPointer<CSetupState> _pState, CStr _Channel)
		{
			auto Channel = co_await fg_DownloadJson(_pState, _Channel);

			CStr ManifestURL;
			{
				auto CaptureScope = co_await (g_CaptureExceptions % ("Unexpected contents of '{}'"_f << _Channel));
				for (auto &Item : Channel["channelItems"].f_Array())
				{
					if (Item["type"].f_String() == "Manifest")
						ManifestURL = Item["payloads"].f_Array()[0]["url"].f_String();
				}
			}

			if (ManifestURL.f_IsEmpty())
				co_return DMibErrorInstance("The Visual Studio channel '{}' has no manifest"_f << _Channel);

			auto Manifest = co_await fg_DownloadJson(_pState, ManifestURL);

			auto CaptureScope = co_await (g_CaptureExceptions % ("Unexpected contents of '{}'"_f << ManifestURL));

			TCMap<CStr, CPackage *> Missing;
			for (auto &Package : _pState->m_Packages)
			{
				if (Package.m_Source == EPackageSource::mc_VisualStudio)
					Missing[Package.m_Name.f_LowerCase()] = &Package;
			}

			for (auto &Entry : Manifest["packages"].f_Array())
			{
				CStr ID = Entry["id"].f_String().f_LowerCase();
				auto *pMissing = Missing.f_FindEqual(ID);
				if (!pMissing)
					continue;

				auto &Payloads = Entry["payloads"].f_Array();
				if (Payloads.f_GetLen() != 1)
					DMibError("The package {} has {} files instead of one"_f << Entry["id"].f_String() << Payloads.f_GetLen());

				auto &Package = **pMissing;
				Package.m_Version = Entry["version"].f_String();
				Package.m_URL = Payloads[0]["url"].f_String();
				Package.m_Hash = Payloads[0]["sha256"].f_String();
				Package.m_HashType = EPackageHash::mc_SHA256Hex;
				Package.m_nBytes = uint64(Payloads[0]["size"].f_Integer());
				Missing.f_Remove(ID);
			}

			if (!Missing.f_IsEmpty())
			{
				CStr Names;
				for (auto &pPackage : Missing)
					fg_AddStrSep(Names, pPackage->m_Name, ", ");

				DMibError("The Visual Studio channel '{}' doesn't have these packages: {}"_f << _Channel << Names);
			}

			co_return {};
		}

		// Expand the wildcards of each component, as a search only takes them in the last one.
		TCVector<CStr> fg_FindDirectories(CStr const &_Root, CStr const &_Pattern)
		{
			TCVector<CStr> Directories = {_Root};
			for (auto &Component : _Pattern.f_Split("/"))
			{
				TCVector<CStr> Found;
				for (auto &Directory : Directories)
				{
					CFile::CFindFilesOptions Options(Directory / Component, false);
					Options.m_AttribMask = EFileAttrib_Directory;
					for (auto &File : CFile::fs_FindFiles(Options))
					{
						if (!(File.m_Attribs & EFileAttrib_Link))
							Found.f_Insert(File.m_Path);
					}
				}
				Directories = fg_Move(Found);
			}

			return Directories;
		}

		// The paths that the includes of a header or resource file name, with / as separator.
		void fg_AddIncludes(CStr const &_File, TCSet<CStr> &o_Includes)
		{
			// Some headers aren't UTF-8, but the directives are ASCII in all of them
			auto Contents = CFile::fs_ReadFile(_File);
			ch8 const *pParse = reinterpret_cast<ch8 const *>(Contents.f_GetArray());
			ch8 const *pEnd = pParse + Contents.f_GetLen();

			auto fSkipSpace = [&]
				{
					while (pParse != pEnd && (*pParse == ' ' || *pParse == '\t'))
						++pParse;
				}
			;

			while (pParse != pEnd)
			{
				fSkipSpace();
				if (pParse != pEnd && *pParse == '#')
				{
					++pParse;
					fSkipSpace();

					constexpr umint c_IncludeLength = 7;
					if (umint(pEnd - pParse) > c_IncludeLength && CStr(pParse, c_IncludeLength) == "include")
					{
						pParse += c_IncludeLength;
						fSkipSpace();
						if (pParse != pEnd && (*pParse == '<' || *pParse == '"'))
						{
							ch8 Terminator = *pParse == '<' ? '>' : '"';
							ch8 const *pStart = ++pParse;
							while (pParse != pEnd && *pParse != Terminator && *pParse != '\n')
								++pParse;

							if (pParse != pEnd && *pParse == Terminator)
								o_Includes[CStr(pStart, pParse - pStart).f_ReplaceChar('\\', '/')];
						}
					}
				}

				while (pParse != pEnd && *pParse != '\n')
					++pParse;
				if (pParse != pEnd)
					++pParse;
			}
		}

		// Link the spelling _Path of a file or directory to the one on disk, component by component.
		void fg_AddCaseAlias(CStr const &_Directory, TCMap<CStr, CStr> const &_ActualPaths, CStr const &_Path)
		{
			if (!fg_IsSafeRelativePath(_Path))
				return;

			auto *pActual = _ActualPaths.f_FindEqual(_Path.f_LowerCase());
			if (!pActual || *pActual == _Path)
				return;

			auto Wanted = _Path.f_Split("/");
			auto Actual = pActual->f_Split("/");

			CStr Directory = _Directory;
			for (umint iComponent = 0; iComponent < Actual.f_GetLen(); ++iComponent)
			{
				CStr Link = Directory / Wanted[iComponent];
				if (Wanted[iComponent] != Actual[iComponent] && !CFile::fs_FileExists(Link, EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link))
					CFile::fs_CreateSymbolicLink(Actual[iComponent], Link, iComponent + 1 == Actual.f_GetLen() ? EFileAttrib_None : EFileAttrib_Directory, ESymbolicLinkFlag_Relative);

				Directory = Directory / Actual[iComponent];
			}
		}

		void fg_AddCaseAliases(CStr const &_Root, TCVector<CStr> const &_Patterns, TCVector<CStr> const &_Aliases)
		{
			TCMap<CStr, TCMap<CStr, CStr>> Directories;
			TCSet<CStr> Aliases;
			Aliases.f_AddContainer(_Aliases);

			for (auto &Pattern : _Patterns)
			{
				for (auto &Directory : fg_FindDirectories(_Root, Pattern))
				{
					auto Mapped = Directories(Directory);
					if (!Mapped.f_WasCreated())
						continue;

					for (auto &File : CFile::fs_FindFiles(CFile::CFindFilesOptions(Directory / "*", true)))
					{
						if (File.m_Attribs & EFileAttrib_Link)
							continue;

						CStr Path = CFile::fs_MakePathRelative(File.m_Path, Directory);
						(*Mapped)[Path.f_LowerCase()] = Path;

						if (File.m_Attribs & EFileAttrib_Directory)
							continue;

						CStr Extension = CFile::fs_GetExtension(Path).f_LowerCase();
						if (Extension.f_IsEmpty() || Extension == "h" || Extension == "hpp" || Extension == "inl" || Extension == "rc" || Extension == "ver")
						{
							TCSet<CStr> Includes;
							fg_AddIncludes(File.m_Path, Includes);
							Aliases += Includes;

							// A header can also be beside the one that includes it
							if (CStr IncludingDirectory = CFile::fs_GetPath(Path))
							{
								for (auto &Include : Includes)
									Aliases[IncludingDirectory / Include];
							}
						}
					}
				}
			}

			for (auto &ActualPaths : Directories)
			{
				auto &Directory = Directories.fs_GetKey(ActualPaths);
				for (auto &Path : ActualPaths)
					fg_AddCaseAlias(Directory, ActualPaths, ActualPaths.fs_GetKey(Path));

				for (auto &Alias : Aliases)
					fg_AddCaseAlias(Directory, ActualPaths, Alias);
			}
		}

		bool fg_IsCaseSensitive(CStr const &_Directory)
		{
			CFile::fs_WriteStringToFile(_Directory / "CaseSensitive", "", false);
			return !CFile::fs_FileExists(_Directory / "casesensitive", EFileAttrib_File);
		}

		TCVector<CPackage> fg_ParsePackages(CEJsonSorted const &_Packages)
		{
			TCVector<CPackage> Packages;
			TCMap<CStr, CEJsonSorted> Seen;

			for (auto &PackageJson : _Packages.f_Array())
			{
				CPackage Package;
				Package.m_Source = PackageJson["Source"].f_String() == "NuGet" ? EPackageSource::mc_NuGet : EPackageSource::mc_VisualStudio;
				Package.m_Name = PackageJson["Name"].f_String();
				Package.m_Version = PackageJson["Version"].f_String();
				Package.m_PathsJson = PackageJson["Paths"];

				// Several modules can need the same package, but they have to agree on it
				auto SeenPackage = Seen(Package.m_Name.f_LowerCase(), PackageJson);
				if (!SeenPackage.f_WasCreated())
				{
					if (*SeenPackage != PackageJson)
						DMibError("The Windows setup package {} is defined in different ways"_f << Package.m_Name);

					continue;
				}

				if (Package.m_Name.f_IsEmpty() || (Package.m_Source == EPackageSource::mc_NuGet) != !Package.m_Version.f_IsEmpty())
					DMibError("The Windows setup package '{}' needs a name, and a version only when it is from NuGet"_f << Package.m_Name);

				for (auto &PathJson : PackageJson["Paths"].f_Array())
				{
					auto &Path = Package.m_Paths.f_Insert();
					Path.m_From = PathJson["From"].f_String();
					Path.m_To = PathJson["To"].f_String();
					if (!fg_IsSafeRelativePath(Path.m_From) || !fg_IsSafeRelativePath(Path.m_To))
						DMibError("The Windows setup package {} has an invalid path: '{}' to '{}'"_f << Package.m_Name << Path.m_From << Path.m_To);
				}

				Packages.f_Insert(fg_Move(Package));
			}

			return Packages;
		}
	}

	// Set up a root with the packages of MalterlibWindowsSetup_Packages, installing those that it doesn't have in the wanted version. The
	// properties are evaluated in the root entity, as the repositories are, so no platform or configuration has to be generated.
	auto CBuildSystem::f_Action_SetupWindows(CGenerateOptions const &_GenerateOptions, CWindowsSetupOptions const &_Options) -> TCUnsafeFuture<CBuildSystem::ERetry>
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		CGenerateEphemeralState GenerateState;
		if (ERetry Retry = co_await fp_GeneratePrepare(_GenerateOptions, GenerateState, nullptr); Retry != ERetry_None)
			co_return Retry;

		auto &RootEntity = mp_Data.m_RootEntity;
		if (!RootEntity.f_Data().m_VariableDefinitions.f_FindEqual(gc_ConstKey_MalterlibWindowsSetup_Packages))
			co_return DMibErrorInstance("This build system doesn't declare MalterlibWindowsSetup_Packages. Update Malterlib/Core");

		TCSharedPointer<CSetupState> pState = fg_Construct();
		auto &State = *pState;
		State.m_fOutput = mp_fOutputConsole;
		CStr Root = f_EvaluateEntityPropertyString(RootEntity, gc_ConstKey_MalterlibWindowsSetup_Directory);
		if (!CFile::fs_IsPathAbsolute(Root))
			co_return DMibErrorInstance("MalterlibWindowsSetup_Directory has to be an absolute path, not '{}'"_f << Root);

		State.m_Root = CFile::fs_GetExpandedPath(Root);
		State.m_StateFile = State.m_Root / "WindowsSetup.json";
		State.m_Packages = fg_ParsePackages(f_EvaluateEntityProperty(RootEntity, gc_ConstKey_MalterlibWindowsSetup_Packages).f_Get());

		CStr NuGetSource = f_EvaluateEntityPropertyString(RootEntity, gc_ConstKey_MalterlibWindowsSetup_NuGetSource);
		CStr VisualStudioChannel = f_EvaluateEntityPropertyString(RootEntity, gc_ConstKey_MalterlibWindowsSetup_VisualStudioChannel);
		CEJsonSorted Licenses = f_EvaluateEntityProperty(RootEntity, gc_ConstKey_MalterlibWindowsSetup_Licenses).f_Move();
		auto CaseAliasDirectories = f_EvaluateEntityPropertyStringArray(RootEntity, gc_ConstKey_MalterlibWindowsSetup_CaseAliasDirectories);
		auto CaseAliases = f_EvaluateEntityPropertyStringArray(RootEntity, gc_ConstKey_MalterlibWindowsSetup_CaseAliases);

		for (auto &Pattern : CaseAliasDirectories)
		{
			if (!fg_IsSafeRelativePath(Pattern))
				co_return DMibErrorInstance("MalterlibWindowsSetup_CaseAliasDirectories has an invalid path: '{}'"_f << Pattern);
		}

		// Checkouts share the root, so their setups wait for each other
		TCUniquePointer<CBuildSystemLock> pLock;
		if (!_Options.m_bPretend)
		{
			CFile::fs_CreateDirectory(State.m_Root);
			pLock = co_await f_Lock
				(
					State.m_Root / ".setup_windows_lock"
					, "setup of the Windows files in '{}'"_f << State.m_Root
					, CBuildSystemLockSettings{.m_Wait = EBuildSystemLockWait::mc_Wait, .m_Timeout = _GenerateOptions.m_LockSettings.m_Timeout}
				)
			;
		}

		State.m_State = EJsonType_Object;
		if (CFile::fs_FileExists(State.m_StateFile, EFileAttrib_File))
			State.m_State = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(State.m_StateFile, true), State.m_StateFile);

		State.m_pCancelled = f_GetCancelledPointer();
		State.m_HttpClient = fg_Construct(CHttpClientActor::CCertificateConfig{}, gc_DownloadStallTimeout);
		auto DestroyHttpClient = co_await fg_AsyncDestroy(State.m_HttpClient);

		bool bNuGet = false;
		bool bVisualStudio = false;
		for (auto &Package : State.m_Packages)
			(Package.m_Source == EPackageSource::mc_NuGet ? bNuGet : bVisualStudio) = true;

		if (bNuGet)
			co_await fg_ResolveNuGetPackages(pState, NuGetSource);
		if (bVisualStudio)
			co_await fg_ResolveVisualStudioPackages(pState, VisualStudioChannel);
		co_await f_CheckCancelled();

		TCVector<CPackage> ToInstall;
		uint64 nBytes = 0;
		for (auto &Package : State.m_Packages)
		{
			auto *pPackages = fg_Const(State.m_State).f_GetMember("Packages", EEJsonType_Object);
			auto *pInstalled = pPackages ? pPackages->f_GetMember(Package.m_Name) : nullptr;
			if (pInstalled && *pInstalled == Package.f_InstalledState())
				continue;

			nBytes += Package.m_nBytes;
			ToInstall.f_Insert(Package);
		}
		State.m_Packages = fg_Move(ToInstall);

		if (_Options.m_bPretend)
		{
			for (auto &Package : State.m_Packages)
				f_OutputConsole("Would install {}\n"_f << Package.f_Description());

			f_OutputConsole("{} packages, {} MB, to install in '{}'\n"_f << State.m_Packages.f_GetLen() << ((nBytes + 999'999) / 1'000'000) << State.m_Root);
			co_return ERetry_None;
		}

		auto *pAccepted = fg_Const(State.m_State).f_GetMember("AcceptedLicenses");
		CEJsonSorted Accepted = pAccepted ? *pAccepted : CEJsonSorted(EJsonType_Array);
		bool bAccepted = true;
		for (auto &License : Licenses.f_Array())
		{
			if (Accepted.f_Array().f_Contains(License) < 0)
			{
				bAccepted = false;
				Accepted.f_Insert(License);
			}
		}

		if (!State.m_Packages.f_IsEmpty() && !_Options.m_bAcceptLicenses && !bAccepted)
		{
			CStr Message = "The files are Microsoft's, and are downloaded from Microsoft under these licenses:\n";
			for (auto &License : Licenses.f_Array())
				Message += "    {}: {}\n"_f << License["Name"].f_String() << License["URL"].f_String();

			co_return DMibErrorInstance(Message + "Run the command with --accept-licenses if you accept them");
		}

		// An interrupted setup leaves its directory
		State.m_TempDirectory = State.m_Root / ".temp";
		if (CFile::fs_FileExists(State.m_TempDirectory))
			CFile::fs_DeleteDirectoryRecursive(State.m_TempDirectory, true);
		CFile::fs_CreateDirectory(State.m_TempDirectory);

		// This runs after the locals are destroyed, so it keeps the lock until the directory is deleted
		auto DestroyTempDirectory = co_await fg_AsyncDestroy
			(
				[TempDirectory = State.m_TempDirectory, pLock = TCSharedPointer<TCUniquePointer<CBuildSystemLock>>(fg_Construct(fg_Move(pLock)))]() -> TCFuture<void>
				{
					auto CaptureScope = co_await (g_CaptureExceptions % "Failed to delete the temporary directory of the Windows setup");
					CFile::fs_DeleteDirectoryRecursive(TempDirectory, true);

					co_return {};
				}
			)
		;

		if (!State.m_Packages.f_IsEmpty())
		{
			State.m_State["AcceptedLicenses"] = Accepted;

			// Files are added below, so the links have to be brought up to date even when this is interrupted
			State.m_State.f_RemoveMember("CaseAliases");
			fg_WriteState(State);

			TCFutureVector<void> Results;
			for (umint iInstall = 0; iInstall < gc_nConcurrentPackages; ++iInstall)
				fg_InstallPackages(pState) > Results;

			// Every installation is waited for, as they use the temporary directory, before the first error is reported
			for (auto &Result : co_await fg_AllDoneWrapped(Results))
				co_await fg_Move(Result);

			co_await f_CheckCancelled();
		}

		if (fg_IsCaseSensitive(State.m_TempDirectory))
		{
			CEJsonSorted AliasSettings{"Directories"_= CaseAliasDirectories, "Aliases"_= CaseAliases};
			auto *pAliases = fg_Const(State.m_State).f_GetMember("CaseAliases");
			if (!pAliases || *pAliases != AliasSettings)
			{
				f_OutputConsole("Adding links for names in other cases\n");

				co_await
					(
						g_Dispatch(fg_BlockingActor()) / [Root = State.m_Root, CaseAliasDirectories, CaseAliases]()
						{
							fg_AddCaseAliases(Root, CaseAliasDirectories, CaseAliases);
						}
					)
				;

				State.m_State["CaseAliases"] = AliasSettings;
				fg_WriteState(State);
			}
		}

		f_OutputConsole("The Windows files in '{}' are up to date\n"_f << State.m_Root);

		co_return ERetry_None;
	}
}
