// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_BootstrapPackage.h"
#include "Malterlib_BuildSystem_Repository.h"

#include <Mib/Cryptography/SignFiles>

namespace NMib::NBuildSystem::NBootstrapPackage
{
	namespace
	{
		constexpr CStr const &gc_ContentsFileName = gc_Str<"MToolBootstrapPackage.bound.json">.m_Str;
		constexpr ch8 gc_VersionFileName[] = "Bootstrap.version";

		// Keep names compatible with the shell patterns in ReadBootstrapEntries and ReadBootstrapContents.
		void fg_CheckName(CStr const &_Name)
		{
			bool bValid = !_Name.f_IsEmpty() && _Name[0] != '.' && _Name[0] != '-';
			for (umint iChar = 0; iChar < umint(_Name.f_GetLen()); ++iChar)
			{
				ch8 Char = _Name[iChar];
				if (!fg_CharIsAnsiAlphabetical(Char) && !fg_CharIsNumber(Char) && Char != '.' && Char != '_' && Char != '-')
					bValid = false;
			}

			if (!bValid)
				DMibError("Invalid bootstrap entry name '{}'"_f << _Name);
		}

		CStr fg_GetFileDigest(CStr const &_File)
		{
			return CFile::fs_GetFileChecksum_SHA512(_File).f_GetString();
		}

		void fg_CheckVersionFile(CStr const &_Directory, CIdentity const &_Identity)
		{
			// Read raw bytes because text decoding could strip a byte order mark that mib would reject.
			auto Data = CFile::fs_ReadFile(_Directory / gc_VersionFileName);
			CStr Version((ch8 const *)Data.f_GetArray(), Data.f_GetLen());
			if (Version != _Identity.m_Version && Version != _Identity.m_Version + "\n")
				DMibError("{} must contain exactly '{}' with at most one trailing newline"_f << gc_VersionFileName << _Identity.m_Version);
		}

		void fg_CheckAliases(CContents const &_Contents)
		{
			for (auto const &Entry : _Contents.m_Aliases.f_Entries())
			{
				if (!_Contents.m_Files.f_FindEqual(Entry.f_Value()))
					DMibError("Symbolic link '{}' must point to a packaged file. Invalid target '{}'"_f << Entry.f_Key() << Entry.f_Value());
			}
		}

		struct CListing
		{
			TCSet<CStr> m_Files;
			TCMap<CStr, CStr> m_Aliases;
		};

		// _Names and _Details are the lines that bsdtar prints with -tf and -tvf.
		CListing fg_ParseListing(TCVector<CStr> const &_Names, TCVector<CStr> const &_Details)
		{
			if (_Names.f_GetLen() != _Details.f_GetLen())
				DMibError("The two archive listings have different entry counts");

			CListing Listing;
			for (umint iEntry = 0; iEntry < _Names.f_GetLen(); ++iEntry)
			{
				auto const &Name = _Names[iEntry];
				auto const &Detail = _Details[iEntry];
				fg_CheckName(Name);

				if (Listing.m_Files.f_FindEqual(Name) || Listing.m_Aliases.f_FindEqual(Name))
					DMibError("Duplicate archive entry '{}'"_f << Name);

				CStr LinkPrefix = " {} -> "_f << Name;
				aint iLink = Detail.f_Find(LinkPrefix);
				if (Detail.f_StartsWith("-") && Detail.f_EndsWith(" " + Name))
					Listing.m_Files[Name];
				else if (Detail.f_StartsWith("l") && iLink >= 0)
					Listing.m_Aliases[Name] = Detail.f_Extract(iLink + LinkPrefix.f_GetLen());
				else
					DMibError("'{}' must be a regular file or a symbolic link"_f << Name);
			}

			for (auto const &File : fg_GetSignedContentsFileNames())
			{
				if (!Listing.m_Files.f_Remove(File))
					DMibError("The archive is missing '{}'"_f << File);
			}

			return Listing;
		}

		CContents fg_ReadSignedContents(CStr const &_Directory, CTrustedRoots const &_Roots)
		{
			auto Files = fg_GetSignedContentsFileNames();
			CByteVector Data = CFile::fs_ReadFile(_Directory / Files[0]);
			fg_VerifyDetachedSignature
				(
					Data
					,
					{
						.m_Signature = CFile::fs_ReadFile(_Directory / Files[1])
						, .m_Certificate = CFile::fs_ReadFile(_Directory / Files[2])
						, .m_TimestampToken = CFile::fs_ReadFile(_Directory / Files[3])
						, .m_PostQuantumSignature = CFile::fs_ReadFile(_Directory / Files[4])
						, .m_PostQuantumCertificate = CFile::fs_ReadFile(_Directory / Files[5])
					}
					, _Roots.m_Release
					,
					{
						.m_Flags = EVerifyFlag::mc_Default | EVerifyFlag::mc_RequireKeyUsage
						, .m_TimestampTrustedCACertificates = _Roots.m_Timestamp
						, .m_PostQuantumTrustedCACertificates = _Roots.m_PostQuantum
						, .m_AllowedKeyTypes = {CPublicKeySettings_EC_Secp521r1{}}
					}
				)
			;

			return CContents::fs_FromString(CStr((ch8 const *)Data.f_GetArray(), Data.f_GetLen()));
		}

		void fg_CheckListing(CListing &&_Listing, CContents const &_Contents, CIdentity const &_Identity)
		{
			auto const &Signed = _Contents.m_Identity;
			if (Signed != _Identity)
			{
				DMibError
					(
						"The signed list specifies version {} for {} {}. Expected version {} for {} {}"_f
						<< Signed.m_Version
						<< Signed.m_Platform
						<< Signed.m_Architecture
						<< _Identity.m_Version
						<< _Identity.m_Platform
						<< _Identity.m_Architecture
					)
				;
			}

			for (auto const &Entry : _Contents.m_Files.f_Entries())
			{
				if (!_Listing.m_Files.f_Remove(Entry.f_Key()))
					DMibError("The archive is missing the signed file '{}'"_f << Entry.f_Key());
			}

			if (!_Listing.m_Files.f_IsEmpty())
				DMibError("The signed list has no regular file named '{}'"_f << *_Listing.m_Files.f_FindSmallest());

			if (_Listing.m_Aliases != _Contents.m_Aliases)
				DMibError("The archive's symbolic links differ from the signed list");

			// mib rejects an installation without these
			for (auto pName : {"MTool", "mib"})
			{
				CStr Name = pName;
				if (_Identity.m_Platform == "Windows")
					Name += ".exe";

				if (!_Contents.m_Files.f_FindEqual(Name) && !_Contents.m_Aliases.f_FindEqual(Name))
					DMibError("A bootstrap package must include '{}'"_f << Name);
			}
		}

		void fg_CheckFiles(CStr const &_Directory, CContents const &_Contents)
		{
			for (auto const &Entry : _Contents.m_Files.f_Entries())
			{
				if (fg_GetFileDigest(_Directory / Entry.f_Key()) != Entry.f_Value())
					DMibError("The SHA-512 digest of '{}' differs from the signed digest"_f << Entry.f_Key());
			}

			fg_CheckVersionFile(_Directory, _Contents.m_Identity);
		}

		TCFuture<void> fg_Extract(CStr _Archive, CStr _Directory, TCVector<CStr> _Files)
		{
			TCVector<CStr> Params{"-xf", _Archive, "--no-same-owner", "--"};
			Params.f_Insert(_Files);
			co_await NRepository::fg_LaunchBsdTar(Params, _Directory);

			co_return {};
		}

		TCFuture<void> fg_VerifyArchiveIn(CStr _Archive, CStr _Directory, CIdentity _Identity, CTrustedRoots _Roots)
		{
			auto Capture = co_await g_CaptureExceptions;

			// Include metadata entries that macOS hides but other tar implementations list as files.
			CStr Names = co_await NRepository::fg_LaunchBsdTar({"--options", "!mac-ext", "-tf", _Archive}, _Directory);
			CStr Details = co_await NRepository::fg_LaunchBsdTar({"--options", "!mac-ext", "-tvf", _Archive}, _Directory);
			CListing Listing = fg_ParseListing(Names.f_SplitLine<true>(), Details.f_SplitLine<true>());

			co_await fg_Extract(_Archive, _Directory, fg_GetSignedContentsFileNames());

			auto BlockingActor = fg_BlockingActor();
			CContents Contents = co_await
				(
					g_Dispatch(BlockingActor) / [_Directory, _Roots]
					{
						return fg_ReadSignedContents(_Directory, _Roots);
					}
				)
			;
			fg_CheckListing(fg_Move(Listing), Contents, _Identity);

			TCVector<CStr> SignedFiles;
			for (auto const &Entry : Contents.m_Files.f_Entries())
				SignedFiles.f_InsertLast(Entry.f_Key());
			co_await fg_Extract(_Archive, _Directory, fg_Move(SignedFiles));

			co_await
				(
					g_Dispatch(BlockingActor) / [_Directory, Contents]
					{
						fg_CheckFiles(_Directory, Contents);
					}
				)
			;

			co_return {};
		}
	}

	// mib parses this layout line by line, including indentation and member order.
	CStr CContents::f_ToString() const
	{
		CStr Result
			= "{{\n\t\"BootstrapVersion\": \"{}\",\n\t\"Platform\": \"{}\",\n\t\"Architecture\": \"{}\",\n"_f << m_Identity.m_Version << m_Identity.m_Platform << m_Identity.m_Architecture
		;

		auto fAddMap = [&](CStr const &_Name, TCMap<CStr, CStr> const &_Map)
			{
				Result += "\t\"{}\": {{\n"_f << _Name;
				umint nLeft = _Map.f_GetLen();
				for (auto const &Entry : _Map.f_Entries())
					Result += "\t\t\"{}\": \"{}\"{}\n"_f << Entry.f_Key() << Entry.f_Value() << (--nLeft ? "," : "");
				Result += "\t}";
			}
		;
		fAddMap("Files", m_Files);
		Result += ",\n";
		fAddMap("Aliases", m_Aliases);
		Result += "\n}\n";

		return Result;
	}

	CContents CContents::fs_FromString(CStr const &_String)
	{
		CJsonSorted Json = CJsonSorted::fs_FromString(_String);

		CContents Contents;
		Contents.m_Identity = {Json["BootstrapVersion"].f_String(), Json["Platform"].f_String(), Json["Architecture"].f_String()};

		for (auto pMap : {&CContents::m_Files, &CContents::m_Aliases})
		{
			for (auto const &Member : Json[pMap == &CContents::m_Files ? "Files" : "Aliases"].f_Object())
			{
				fg_CheckName(Member.f_Name());
				(Contents.*pMap)[Member.f_Name()] = Member.f_Value().f_String();
			}
		}

		if (Contents.f_ToString() != _String)
			DMibError("{} must use the layout written by prepare-release-package"_f << gc_ContentsFileName);
		fg_CheckAliases(Contents);

		return Contents;
	}

	CContents CContents::fs_FromDirectory(CStr const &_Directory, TCVector<CStr> const &_Files, CIdentity const &_Identity)
	{
		CContents Contents;
		Contents.m_Identity = _Identity;

		for (auto const &File : _Files)
		{
			fg_CheckName(File);

			auto Attributes = CFile::fs_GetAttributesOnLink(_Directory / File);
			if (Attributes & EFileAttrib_Link)
				Contents.m_Aliases[File] = CFile::fs_ResolveSymbolicLink(_Directory / File);
			else if (Attributes & EFileAttrib_File)
				Contents.m_Files[File] = fg_GetFileDigest(_Directory / File);
			else
				DMibError("'{}' must be a regular file or a symbolic link"_f << File);
		}

		fg_CheckAliases(Contents);

		if (!Contents.m_Files.f_FindEqual(gc_VersionFileName))
			DMibError("The package has no {}"_f << gc_VersionFileName);
		fg_CheckVersionFile(_Directory, _Identity);

		return Contents;
	}

	// fg_ReadSignedContents relies on this order when assembling CDetachedSignature.
	TCVector<CStr> fg_GetSignedContentsFileNames()
	{
		TCVector<CStr> Files{gc_ContentsFileName};
		for (auto pSuffix : {".sig", ".crt", ".tst", ".pq.sig", ".pq.crt"})
			Files.f_InsertLast(gc_ContentsFileName + pSuffix);

		return Files;
	}

	// Verify the finished archive before publication. Release checks always require both signatures.
	TCFuture<void> fg_VerifyArchive(CStr _Archive, CIdentity _Identity, CTrustedRoots _Roots)
	{
		CStr Directory = CFile::fs_GetUserHomeDirectory() / ".Malterlib/temp" / fg_FastRandomID();
		auto BlockingActor = fg_BlockingActor();
		co_await
			(
				g_Dispatch(BlockingActor) / [Directory]
				{
					CFile::fs_CreateDirectory(Directory);
				}
			)
		;
		auto Cleanup = g_BlockingActorSubscription / [Directory]
			{
				CFile::fs_DeleteDirectoryRecursive(Directory);
			}
		;

		auto Result = co_await fg_VerifyArchiveIn(_Archive, Directory, _Identity, _Roots).f_Wrap();
		co_await Cleanup->f_Destroy();
		if (!Result)
			co_return DMibErrorInstance("The bootstrap package '{}' is not valid: {}"_f << CFile::fs_GetFile(_Archive) << Result.f_GetExceptionStr());

		co_return {};
	}
}
