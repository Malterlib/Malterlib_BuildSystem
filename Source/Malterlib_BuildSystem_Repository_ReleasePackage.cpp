// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_BootstrapPackage.h"
#include "Malterlib_BuildSystem_Repository.h"
#include "Malterlib_BuildSystem_RepositorySignatures.h"

#include <Mib/CommandLine/AnsiEncodingParse>
#include <Mib/CommandLine/TableRenderer>
#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Git/Helpers/Credentials>
#include <Mib/Git/HostingProvider>
#include <Mib/Git/Policy>

namespace NMib::NBuildSystem
{
	namespace NRepository
	{
		TCFuture<CStr> fg_LaunchBsdTar(TCVector<CStr> _Params, CStr _WorkingDirectory)
		{
			TCActor<CProcessLaunchActor> ProcessLaunch = fg_Construct();
			auto Destroy = co_await fg_AsyncDestroy(ProcessLaunch);

			CProcessLaunchActor::CSimpleLaunch SimpleLaunch
				(
					CFile::fs_GetProgramDirectory() / ("bsdtar" + CFile::mc_ExecutableExtension)
					, _Params
					, _WorkingDirectory
					, CProcessLaunchActor::ESimpleLaunchFlag_GenerateExceptionOnNonZeroExitCode
				)
			;

			co_return (co_await ProcessLaunch(&CProcessLaunchActor::f_LaunchSimple, fg_Move(SimpleLaunch))).f_GetStdOut();
		}

		// _SignCommand contains the MalterlibCloud executable followed by options such as --authority.
		TCFuture<void> fg_LaunchSignCommand(TCVector<CStr> _SignCommand, TCVector<CStr> _Params, CStr _File)
		{
			if (_SignCommand.f_IsEmpty())
				co_return DMibErrorInstance("Specify the path to MalterlibCloud in --sign-command");

			// MalterlibCloud expects the command name before its options.
			TCVector<CStr> Params{"--code-signing-manager-sign-files"};
			for (umint iParam = 1; iParam < _SignCommand.f_GetLen(); ++iParam)
				Params.f_InsertLast(_SignCommand[iParam]);
			Params.f_Insert(_Params);
			Params.f_Insert({"--input", _File});

			TCActor<CProcessLaunchActor> ProcessLaunch = fg_Construct();
			auto Destroy = co_await fg_AsyncDestroy(ProcessLaunch);
			co_await
				(
					ProcessLaunch
					(
						&CProcessLaunchActor::f_LaunchSimple
						, CProcessLaunchActor::CSimpleLaunch(_SignCommand[0], Params, CFile::fs_GetPath(_File), CProcessLaunchActor::ESimpleLaunchFlag_GenerateExceptionOnNonZeroExitCode)
					)
					% ("Cannot sign '{}'"_f << _File)
				)
			;

			co_return {};
		}
	}

	namespace
	{
		// The MTool binary carries this text so that a release can check which MToolVersion the MTool it packages has,
		// for any platform, without running it.
		assure_used constexpr ch8 gc_MToolVersionMarker[] = "MalterlibMToolVersion=6;";

		consteval uint32 fg_MToolVersionMarkerVersion()
		{
			uint32 Version = 0;
			umint iChar = 0;
			while (gc_MToolVersionMarker[iChar] != '=')
				++iChar;

			for (++iChar; gc_MToolVersionMarker[iChar] != ';'; ++iChar)
				Version = Version * 10 + uint32(gc_MToolVersionMarker[iChar] - '0');

			return Version;
		}

		static_assert(fg_MToolVersionMarkerVersion() == CBuildSystem::mc_MToolVersion, "Update gc_MToolVersionMarker with mc_MToolVersion");

		TCFuture<void> fg_CheckMToolVersion(CStr _RepoDir, NRepository::CReleasePackage::CPackage _Package)
		{
			CStr MarkerPrefix = gc_MToolVersionMarker;
			MarkerPrefix = MarkerPrefix.f_Left(MarkerPrefix.f_FindChar('=') + 1);
			CStr Marker = "{}{};"_f << MarkerPrefix << _Package.m_MToolVersion;
			CStr MToolFile = _RepoDir / _Package.m_MToolFile;

			auto BlockingActorCheckout = fg_BlockingActor();
			bool bFound = co_await
				(
					g_Dispatch(BlockingActorCheckout) / [MToolFile, Marker]() -> bool
					{
						CByteVector FileData = CFile::fs_ReadFile(MToolFile);
						auto *pMarker = (uint8 const *)Marker.f_GetStr();
						umint nMarker = Marker.f_GetLen();

						for (umint iByte = 0; iByte + nMarker <= FileData.f_GetLen(); ++iByte)
						{
							if (NMemory::fg_MemCmp(FileData.f_GetArray() + iByte, pMarker, nMarker) == 0)
								return true;
						}

						return false;
					}
				)
			;

			if (!bFound)
			{
				co_return DMibErrorInstance
					(
						"The MTool in '{}' of package {} does not have MToolVersion {}. Build the MTool of this release and commit it first"_f
						<< MToolFile
						<< _Package.m_PackageName
						<< _Package.m_MToolVersion
					)
				;
			}

			co_return {};
		}

		struct CGetOrCreateRelease
		{
			TCActor<CGitHostingProvider> m_HostingProvider;
			CStr m_Repository;
			CStr m_TagName;
			CStr m_SourceReference;
			CStr m_Description;
			bool m_bMakeLatest = true;
		};

		TCFuture<CGitHostingProvider::CRelease> fg_GetOrCreateRelease(CGetOrCreateRelease _Options)
		{
			CGitHostingProvider::CCreateRelease CreateRelease;
			CreateRelease.m_TagName = _Options.m_TagName;
			CreateRelease.m_Name = CreateRelease.m_TagName;
			CreateRelease.m_Description = _Options.m_Description;
			CreateRelease.m_GenerateReleaseNotes = false;
			CreateRelease.m_Published = true;
			CreateRelease.m_PreRelease = false;
			CreateRelease.m_MakeLatest = _Options.m_bMakeLatest;
			CreateRelease.m_TargetReference = _Options.m_SourceReference;

			CGitHostingProvider::CRelease Release;

			for (umint iRetry = 0;; ++iRetry)
			{
				if (auto ExistingRelease = co_await _Options.m_HostingProvider(&CGitHostingProvider::f_GetRelease, _Options.m_Repository, CreateRelease.m_TagName))
				{
					Release = fg_Move(*ExistingRelease);
					break;
				}

				auto CreateReleaseResult = co_await _Options.m_HostingProvider(&CGitHostingProvider::f_CreateRelease, _Options.m_Repository, CreateRelease).f_Wrap();
				if (CreateReleaseResult)
				{
					Release = *CreateReleaseResult;
					break;
				}

				bool bAlreadyExists = false;
				NException::fg_VisitException<CGitHostingProviderException>
					(
						CreateReleaseResult.f_GetException()
						, [&](CGitHostingProviderException const &_Exception)
						{
							auto &Specific = _Exception.f_GetSpecific();
							if (Specific.f_HasError("TagName", EGitHostingProviderErrorCode::mc_ResourceAlreadyExists))
								bAlreadyExists = true;
							else if (Specific.f_HasError({}, EGitHostingProviderErrorCode::mc_Custom, "Release", "Published releases must have a valid tag"))
								bAlreadyExists = true;
						}
					)
				;

				if (bAlreadyExists && iRetry < 5)
					;
				else
					co_return CreateReleaseResult.f_GetException();
			}

			co_return fg_Move(Release);
		}

		TCFuture<bool> fg_UploadReleaseAsset(TCActor<CGitHostingProvider> _HostingProvider, CStr _Repository, CGitHostingProvider::CRelease _Release, CStr _AssetName, CStr _SourceFile)
		{
			struct CFileReadState
			{
				CFile m_File;
			};

			TCSharedPointer<CFileReadState> pFileReadState = fg_Construct();

			auto CleanupFileState = g_BlockingActorSubscription / [pFileReadState]
				{
					pFileReadState->m_File.f_IsValid();
					pFileReadState->m_File.f_Close();
				}
			;

			uint64 AssetSize;
			{
				auto BlockingActorCheckout = fg_BlockingActor();
				AssetSize = co_await
					(
						g_Dispatch(BlockingActorCheckout) / [_SourceFile, pFileReadState]() -> uint64
						{
							pFileReadState->m_File.f_Open(_SourceFile, EFileOpen_Read | EFileOpen_ShareAll);
							return pFileReadState->m_File.f_GetLength();
						}
					)
				;
			}

			bool bDeletedOld = false;
			for (auto &Asset : _Release.m_Assets)
			{
				if (Asset.m_Name == _AssetName)
				{
					co_await _HostingProvider(&CGitHostingProvider::f_DeleteReleaseAsset, _Repository, Asset.m_Identifier);
					bDeletedOld = true;
					break;
				}
			}

			co_await _HostingProvider
				(
					&CGitHostingProvider::f_UploadReleaseAsset
					, _Repository
					, _Release.m_Identifier
					, CGitHostingProvider::CUploadReleaseAsset
					{
						.m_Name = _AssetName
						, .m_AssetSize = AssetSize
						, .m_fReadData = g_ActorFunctor / [pFileReadState](umint _nBytes) mutable -> TCFuture<CByteVector>
						{
							CByteVector Result;
							{
								auto BlockingActorCheckout = fg_BlockingActor();
								Result = co_await
									(
										g_Dispatch(BlockingActorCheckout) / [pFileReadState, _nBytes]
										{
											auto BytesLeftInFile = pFileReadState->m_File.f_GetLength() - pFileReadState->m_File.f_GetPosition();

											umint BytesToRead = fg_Min(umint(BytesLeftInFile), _nBytes);

											CByteVector Return;
											Return.f_SetLen(BytesToRead);

											pFileReadState->m_File.f_Read(Return.f_GetArray(), BytesToRead);

											return Return;
										}
									)
								;
							}

							if (Result.f_GetLen() != _nBytes)
								co_return DMibErrorInstance("Could not read all bytes from file. {} != {}"_f << Result.f_GetLen() << _nBytes);

							co_return fg_Move(Result);
						}
					}
				)
			;

			co_await CleanupFileState->f_Destroy();

			co_return bDeletedOld;
		}

		using FOutput = NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)>;

		struct CBuiltPackage
		{
			CStr m_Name;
			CStr m_File;
			CActorSubscription m_Cleanup;
		};

		// Keep the returned cleanup subscription alive until the upload finishes.
		TCFuture<CBuiltPackage> fg_BuildPackage(CStr _RepoDir, NRepository::CReleasePackage::CPackage _Package)
		{
			CBuiltPackage Built{.m_Name = _Package.m_PackageName};

			if (!_Package.m_bCompress)
			{
				if (_Package.m_Bootstrap)
					co_return DMibErrorInstance("Bootstrap package {} requires compression"_f << _Package.m_PackageName);

				if (_Package.m_Files.f_GetLen() != 1)
					co_return DMibErrorInstance("An uncompressed package requires exactly one file. Received {vs}"_f << _Package.m_Files);

				Built.m_File = _Package.m_Files[0];
				if (!CFile::fs_FileExists(Built.m_File, EFileAttrib_File))
					co_return DMibErrorInstance("Missing file '{}' in package {}"_f << Built.m_File << _Package.m_PackageName);

				co_return fg_Move(Built);
			}

			CStr Directory = CFile::fs_GetUserHomeDirectory() / ".Malterlib/temp" / fg_FastRandomID();
			Built.m_File = Directory / _Package.m_PackageName;
			Built.m_Cleanup = g_BlockingActorSubscription / [Directory]
				{
					if (CFile::fs_FileExists(Directory))
						CFile::fs_DeleteDirectoryRecursive(Directory);
				}
			;

			auto BlockingActor = fg_BlockingActor();
			co_await
				(
					g_Dispatch(BlockingActor) / [Directory]
					{
						CFile::fs_CreateDirectory(Directory);
					}
				)
			;

			TCVector<CStr> Params{"-cf", Built.m_File};
			if (_Package.m_Bootstrap)
				Params.f_Insert({"--no-mac-metadata", "--no-xattrs"}); // macOS metadata would add unsigned entries.
			Params.f_Insert(_Package.m_CompressArguments);
			Params.f_Insert("--");
			if (_Package.m_Bootstrap)
			{
				for (auto const &File : NBootstrapPackage::fg_GetSignedContentsFileNames())
				{
					if (!CFile::fs_FileExists(_RepoDir / File, EFileAttrib_File))
						co_return DMibErrorInstance("Missing file '{}' in package {}"_f << File << _Package.m_PackageName);

					Params.f_InsertLast(File);
				}
			}
			Params.f_Insert(_Package.m_Files);
			co_await NRepository::fg_LaunchBsdTar(Params, _RepoDir);

			if (_Package.m_Bootstrap)
			{
				auto Roots = co_await
					(
						g_Dispatch(BlockingActor)
						/ [Bootstrap = *_Package.m_Bootstrap]
						{
							// An empty list of timestamp roots would select the system trust store
							if (Bootstrap.m_SignatureCAs.f_IsEmpty() || Bootstrap.m_PostQuantumCAs.f_IsEmpty() || Bootstrap.m_TimestampCAs.f_IsEmpty())
								DMibError("SignatureCAs, PostQuantumCAs and TimestampCAs must each list at least one file");

							return CTrustedRoots::fs_FromFiles(Bootstrap.m_SignatureCAs, Bootstrap.m_PostQuantumCAs, Bootstrap.m_TimestampCAs);
						}
						% ("Cannot read the trusted roots of package {}"_f << _Package.m_PackageName)
					)
				;
				co_await NBootstrapPackage::fg_VerifyArchive(Built.m_File, _Package.m_Bootstrap->m_Identity, fg_Move(Roots));
			}

			co_return fg_Move(Built);
		}

		TCFuture<void> fg_ReleasePackage(CStr _RepoDir, NRepository::CRemoteProperties _RemoteProperties, bool _bPretend, FOutput _fOutput)
		{
			DMibRequire(_RemoteProperties.m_ReleasePackage);

			auto &ReleasePackage = *_RemoteProperties.m_ReleasePackage;

			for (auto &Package : ReleasePackage.m_Packages)
			{
				if (Package.m_MToolFile)
					co_await fg_CheckMToolVersion(_RepoDir, Package);

				// mib downloads a bootstrap version from the release with this name.
				if (Package.m_Bootstrap && ReleasePackage.m_ReleaseName != "bootstrap/" + Package.m_Bootstrap->m_Identity.m_Version)
				{
					co_return DMibErrorInstance
						(
							"For {}, Bootstrap.Version is set to {}, which does not match the release name '{}'"_f
							<< Package.m_PackageName
							<< Package.m_Bootstrap->m_Identity.m_Version
							<< ReleasePackage.m_ReleaseName
						)
					;
				}
			}

			// An upload can delete the previous asset, so finish all builds and required verification first.
			TCVector<CBuiltPackage> BuiltPackages;
			for (auto &Package : ReleasePackage.m_Packages)
				BuiltPackages.f_InsertLast(co_await fg_BuildPackage(_RepoDir, Package));

			if (_bPretend)
			{
				for (auto &Package : BuiltPackages)
					_fOutput("{} - {}: Would release asset {}\n"_f << _RepoDir << ReleasePackage.m_ReleaseName << Package.m_Name, false);

				co_return {};
			}

			NWeb::NHTTP::CUrl Url(_RemoteProperties.m_URL);
			CStr Provider;
			auto &HostName = Url.f_GetHost();
			if (HostName == "github.com")
				Provider = "CGitHostingProviderFactory_CGitHostingProvider_GitHub";
			else
				co_return DMibErrorInstance("Unsupported hosting provider for '{}'"_f << HostName);

			CStr HostingProviderToken = co_await fg_GetGitCredentials(Url, _RepoDir);

			auto HostingProvider = CGitHostingProvider::fs_CreateHostingProvider(Provider);
			auto DestroyHostingProvider = co_await fg_AsyncDestroy(HostingProvider);

			if (HostingProviderToken)
				co_await HostingProvider(&CGitHostingProvider::f_Login, CEJsonSorted{"Token"_= HostingProviderToken});

			CStr GitRepository = CStr::fs_Join(Url.f_GetPath(), "/").f_RemoveSuffix(".git");

			auto Release = co_await fg_GetOrCreateRelease
				(
					CGetOrCreateRelease
					{
						.m_HostingProvider = HostingProvider
						, .m_Repository = GitRepository
						, .m_TagName = ReleasePackage.m_ReleaseName
						, .m_SourceReference = ReleasePackage.m_SourceReference
						, .m_Description = ReleasePackage.m_Description
						, .m_bMakeLatest = ReleasePackage.m_bMakeLatest
					}
				)
			;

			for (auto &Package : BuiltPackages)
			{
				bool bDeletedOld = co_await fg_UploadReleaseAsset(HostingProvider, GitRepository, Release, Package.m_Name, Package.m_File);

				_fOutput("{} - {}: {} asset {}\n"_f << _RepoDir << ReleasePackage.m_ReleaseName << (bDeletedOld ? "Updated" : "Created") << Package.m_Name, false);
			}

			co_return {};
		}

		// All remotes share one signed file list per repository.
		TCOptional<NRepository::CReleasePackage::CPackage> fg_FindBootstrapPackage(TCVector<NRepository::CRemoteProperties const *> const &_Remotes, CStr const &_RepoDir)
		{
			auto fSorted = [](TCVector<CStr> const &_Files)
				{
					TCVector<CStr> Files = _Files;
					Files.f_Sort();
					return Files;
				}
			;

			TCOptional<NRepository::CReleasePackage::CPackage> Found;
			for (auto *pRemote : _Remotes)
			{
				if (!pRemote->m_ReleasePackage)
					continue;

				for (auto const &Package : pRemote->m_ReleasePackage->m_Packages)
				{
					if (!Package.m_Bootstrap)
						continue;

					if (Found && (fSorted(Found->m_Files) != fSorted(Package.m_Files) || Found->m_Bootstrap != Package.m_Bootstrap))
						DMibError("All bootstrap packages in '{}' must have the same files and Bootstrap settings"_f << _RepoDir);

					Found = Package;
				}
			}

			return Found;
		}

		TCFuture<void> fg_PrepareBootstrapPackage(CStr _RepoDir, NRepository::CReleasePackage::CPackage _Package, TCVector<CStr> _SignCommand, FOutput _fOutput)
		{
			CStr ContentsFile = _RepoDir / NBootstrapPackage::fg_GetSignedContentsFileNames()[0];
			auto BlockingActor = fg_BlockingActor();
			co_await
				(
					g_Dispatch(BlockingActor)
					/ [_RepoDir, ContentsFile, Files = _Package.m_Files, Identity = _Package.m_Bootstrap->m_Identity]
					{
						auto Contents = NBootstrapPackage::CContents::fs_FromDirectory(_RepoDir, Files, Identity);

						// Discard stale signatures even when the caller omits --sign-command.
						for (auto const &File : NBootstrapPackage::fg_GetSignedContentsFileNames())
						{
							if (CFile::fs_FileExists(_RepoDir / File))
								CFile::fs_DeleteFile(_RepoDir / File);
						}
						CFile::fs_WriteStringToFile(ContentsFile, Contents.f_ToString(), false);
					}
					% ("Cannot prepare the bootstrap package {}"_f << _Package.m_PackageName)
				)
			;
			_fOutput("Wrote {}\n"_f << ContentsFile, false);

			if (_SignCommand.f_IsEmpty())
				co_return {};

			co_await NRepository::fg_LaunchSignCommand(_SignCommand, {"--format", "detached"}, ContentsFile);

			for (auto const &File : NBootstrapPackage::fg_GetSignedContentsFileNames())
			{
				if (!CFile::fs_FileExists(_RepoDir / File, EFileAttrib_File))
					co_return DMibErrorInstance("Signing '{}' did not write '{}'"_f << ContentsFile << File);
			}
			_fOutput("Signed {}\n"_f << ContentsFile, false);

			co_return {};
		}
	}

	using namespace NRepository;
	auto CBuildSystem::f_Action_Repository_ReleasePackage
		(
			CGenerateOptions const &_GenerateOptions
			, CRepoFilter const &_Filter
			, CReleasePackageOptions const &_Options
			, NStorage::TCSharedPointer<CCommandLineControl> const &_pCommandLine
		)
		-> TCUnsafeFuture<CBuildSystem::ERetry>
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		auto fOutput = this->f_OutputConsoleFunctor();

		CGenerateEphemeralState GenerateState;
		if (ERetry Retry = co_await fp_GeneratePrepare(_GenerateOptions, GenerateState, nullptr); Retry != ERetry_None)
			co_return Retry;

		TCSharedPointer<CFilteredRepos> pFilteredRepositories = fg_Construct(co_await fg_GetFilteredRepos(_Filter, *this, mp_Data, EGetRepoFlag::mc_IncludeReleasePackage));
		[[maybe_unused]] auto &FilteredRepositories = *pFilteredRepositories;

		for (auto &Repos : FilteredRepositories.m_FilteredRepositories)
		{
			for (auto *pRepo : Repos)
			{
				auto &Repo = *pRepo;

				if (_Options.m_bPrepare)
				{
					TCVector<CRemoteProperties const *> Remotes{&Repo.m_OriginProperties};
					for (auto &Remote : Repo.m_Remotes.m_OrderedRemotes)
						Remotes.f_InsertLast(&Remote.m_Properties);

					auto Package = fg_FindBootstrapPackage(Remotes, Repo.m_Location);
					if (!Package)
						continue;

					// Verify the repository before signing its bootstrap file list. The legacy unsigned list cannot authorize a new release.
					if (Repo.m_SignatureVerification)
					{
						auto Trust = CSignatureTrust::fs_Load();
						auto Result = co_await fg_VerifyRepositorySignatures(Repo.m_Location, CSignatureVerificationState::fs_FromConfig(*Repo.m_SignatureVerification), Trust.m_Roots, {});
						if (!Result.f_Succeeded())
							co_return DMibErrorInstance("Cannot prepare package. Verification failed for '{}'.\n{}"_f << Repo.m_Location << fg_DescribeSignatureErrors(Result));
					}

					co_await fg_PrepareBootstrapPackage(Repo.m_Location, *Package, _Options.m_SignCommand, fOutput);

					continue;
				}

				if (Repo.m_OriginProperties.m_ReleasePackage)
					co_await fg_ReleasePackage(Repo.m_Location, Repo.m_OriginProperties, _Options.m_bPretend, fOutput);

				for (auto &Remote : Repo.m_Remotes.m_OrderedRemotes)
				{
					if (Remote.m_Properties.m_ReleasePackage)
						co_await fg_ReleasePackage(Repo.m_Location, Remote.m_Properties, _Options.m_bPretend, fOutput);
				}
			}
		}

		co_return ERetry_None;
	}
}
