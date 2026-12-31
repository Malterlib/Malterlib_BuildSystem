// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_Repository.h"
#include "Malterlib_BuildSystem_RepositorySignatures.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Cryptography/Certificate>
#include <Mib/Cryptography/SignFiles>
#include <Mib/File/ExeFS>
#include <Mib/File/VirtualFSs/MalterlibFS>
#include <Mib/Process/ProcessLaunchActor>

#include <stdio.h>

namespace NMib::NBuildSystem
{
	namespace
	{
		constexpr ch8 gc_StateFile[] = "malterlib/signature-verification-state.json";
		constexpr ch8 gc_CertificatesDirectory[] = ".certificates";

		struct CRepositoryEntry
		{
			bool f_IsLink() const;
			bool f_IsFile() const;

			EFileAttrib m_Attributes = EFileAttrib_None;
			CStr m_Target;
		};

		using CRepositoryEntries = TCMap<CStr, CRepositoryEntry>;

		struct CSignedManifest
		{
			CSignaturePolicy m_Policy;
			TCVector<CByteVector> m_PostQuantumCertificates;
			CSignatureVerificationResult m_Result;
		};

		bool CRepositoryEntry::f_IsLink() const
		{
			return (m_Attributes & EFileAttrib_Link) != 0;
		}

		bool CRepositoryEntry::f_IsFile() const
		{
			return !f_IsLink() && (m_Attributes & EFileAttrib_File) != 0;
		}

		// Skip ignored files only when untracked. Tracked files can match ignore rules too.
		TCFuture<TCSet<CStr>> fg_GetIgnoredFiles(CStr _Directory)
		{
			CStr Output = co_await fg_LaunchGitInWorktree({"-c", "core.quotePath=false", "ls-files", "--others", "--ignored", "--exclude-standard"}, _Directory);

			TCSet<CStr> Files;
			for (auto const &File : Output.f_SplitLine<true>())
				Files[NRepository::fg_UnquoteGitPath(File)];

			co_return Files;
		}

		// CFile treats backslashes as separators even on POSIX. Keep these paths separate for quarantine.
		CRepositoryEntries fg_ReadEntries(CStr const &_Directory, TCSet<CStr> const &_Ignored, TCVector<CStr> &o_Unusable)
		{
			CRepositoryEntries Entries;
			TCVector<CStr> Directories{""};
			while (!Directories.f_IsEmpty())
			{
				CStr Directory = Directories.f_PopBack();

				CFile::CFindFilesOptions Options(_Directory / Directory / "*", false);
				Options.m_AttribMask = EFileAttrib_File | EFileAttrib_Directory | EFileAttrib_Link;
				Options.m_bFailOnError = true;
				for (auto const &File : CFile::fs_FindFiles(Options))
				{
					CStr Path = File.m_Path.f_Extract(_Directory.f_GetLen() + 1);
					if (Path == ".git" || _Ignored.f_FindEqual(Path))
						continue;

					if (Path.f_FindChar('\\') >= 0)
					{
						o_Unusable.f_InsertLast(Path);
						continue;
					}

					CRepositoryEntry Entry{.m_Attributes = CFile::fs_GetAttributesOnLink(_Directory / Path)};
					if (Entry.f_IsLink())
						Entry.m_Target = CFile::fs_ResolveSymbolicLink(_Directory / Path);
					else if (Entry.m_Attributes & EFileAttrib_Directory)
					{
						Directories.f_InsertLast(Path);
						continue;
					}

					Entries[Path] = fg_Move(Entry);
				}
			}

			return Entries;
		}

		void fg_VerifyKnownUnsigned
			(
				CStr const &_Directory
				, CRepositoryEntries const &_Entries
				, CSignatureVerificationState const &_State
				, CKnownUnsignedBinaries const &_Known
				, CSignatureVerificationResult &o_Result
			)
		{
			TCVector<CStr> Unknown;
			for (auto const &Entry : _Entries.f_Entries())
			{
				bool bKnown = false;
				if (Entry.f_Value().f_IsLink())
					bKnown = _Known.m_Links.f_FindEqual(CStr("{} -> {}"_f << Entry.f_Key() << Entry.f_Value().m_Target)) != nullptr;
				else if (Entry.f_Value().f_IsFile())
				{
					if (Entry.f_Key() == _State.m_ProposedManifestPath)
						continue; // The proposal is for review only.

					bKnown = _Known.m_Files.f_FindEqual(CFile::fs_GetFileChecksum_SHA256(_Directory / Entry.f_Key()).f_GetString()) != nullptr;
				}

				if (bKnown)
					++o_Result.m_nVerified;
				else
					Unknown.f_InsertLast(Entry.f_Key());
			}

			if (_Entries.f_IsEmpty())
				o_Result.m_ManifestError = "The worktree has no signed manifest and no files to verify";
			else if (!Unknown.f_IsEmpty())
				o_Result.m_ManifestError = "No signed manifest. MTool does not recognize these unsigned entries: {vs}"_f << Unknown;
		}

		// Signatures refer to shared certificates by their full SHA-512 digest. File names use just the first 32 hex digits.
		TCVector<CByteVector> fg_ReadPostQuantumCertificates(CStr const &_Directory, CRepositoryEntries const &_Entries, CSignatureVerificationResult &o_Result)
		{
			TCVector<CByteVector> Certificates;
			for (auto const &Entry : _Entries.f_Entries())
			{
				CStr Prefix = CStr(gc_CertificatesDirectory) + "/";
				if (!Entry.f_Key().f_StartsWith(Prefix))
					continue;

				try
				{
					if (!Entry.f_Value().f_IsFile())
						DMibError("Expected a regular certificate file");

					auto Certificate = fg_ReadCertificateFile(_Directory / Entry.f_Key());
					CStr Digest = NCryptography::CHash_SHA512::fs_DigestFromData(Certificate).f_GetString();
					if (Entry.f_Key() != Prefix + Digest.f_Left(32) + ".crt")
						DMibError("Compute SHA-512 over the PEM text with LF line endings and one final newline. Use the first 32 hex digits followed by .crt as the file name");

					if (!CCertificate::fs_GetCertificateKeySetting(Certificate).f_IsOfType<CPublicKeySettings_MlDsa_87>())
						DMibError("Expected an ML-DSA-87 certificate");

					Certificates.f_InsertLast(fg_Move(Certificate));
					++o_Result.m_nVerified;
				}
				catch (CException const &_Exception)
				{
					o_Result.m_FileErrors[Entry.f_Key()] = _Exception.f_GetErrorStr();
				}
			}

			return Certificates;
		}

		TCFuture<CStr> fg_ReadText(CStr _File)
		{
			auto BlockingActor = fg_BlockingActor();

			co_return co_await
				(
					g_Dispatch(BlockingActor) / [_File]
					{
						return CFile::fs_ReadStringFromFile(_File, true);
					}
				)
			;
		}

		TCFuture<void> fg_VerifyFile(CStr _File, CTrustedRoots _Roots, TCVector<CByteVector> _PostQuantumCertificates, bool _bRequireTimestamp, CStr _Signature)
		{
			auto Capture = co_await g_CaptureExceptions;

			CEJsonSorted Signature = CEJsonSorted::fs_FromString(_Signature);

			CVerifyOptions Options;
			Options.m_Flags = EVerifyFlag::mc_RequirePostQuantum | EVerifyFlag::mc_RequireKeyUsage;
			if (_bRequireTimestamp)
				Options.m_Flags |= EVerifyFlag::mc_RequireTimestamp;
			Options.m_TimestampTrustedCACertificates = fg_Move(_Roots.m_Timestamp);
			Options.m_PostQuantumTrustedCACertificates = fg_Move(_Roots.m_PostQuantum);
			Options.m_PostQuantumCertificates = fg_Move(_PostQuantumCertificates);
			Options.m_AllowedKeyTypes = {CPublicKeySettings_EC_Secp521r1{}};

			auto fVerify = fg_VerifyFiles(fg_Move(_File), fg_Move(Signature), fg_Move(_Roots.m_Release), fg_Move(Options));
			co_await fVerify();

			co_return {};
		}

		// Check links after files so only verified regular files can serve as targets.
		auto fg_VerifyEntries
			(
				CStr _Directory
				, CRepositoryEntries _Entries
				, CSignaturePolicy _Policy
				, CSignatureVerificationState _State
				, CTrustedRoots _Roots
				, TCVector<CByteVector> _PostQuantumCertificates
				, CSignatureVerificationResult _Result
			)
			-> TCFuture<CSignatureVerificationResult>
		{
			TCSet<CStr> Verified;
			for (auto const &Entry : _Entries.f_Entries())
			{
				CStr const &Path = Entry.f_Key();
				if (Entry.f_Value().f_IsLink() || Path.f_StartsWith(CStr(gc_CertificatesDirectory) + "/"))
					continue;

				if (!Entry.f_Value().f_IsFile())
				{
					_Result.m_FileErrors[Path] = "Expected a regular file or symbolic link";
					continue;
				}

				if (Path == _State.m_ManifestPath || Path == (_State.m_ManifestPath + _State.m_SignatureSuffix) || Path == _State.m_ProposedManifestPath || !_Policy.f_NeedsSignature(Path))
					continue;

				CStr SignaturePath = Path + _Policy.m_SignatureSuffix;
				auto *pSignature = _Entries.f_FindEqual(SignaturePath);
				if (!pSignature || !pSignature->f_IsFile())
				{
					_Result.m_FileErrors[Path] = "Signature file missing or invalid";
					continue;
				}

				auto FileVerified = co_await fg_VerifyFile(_Directory / Path, _Roots, _PostQuantumCertificates, _Policy.m_bRequireTimestamp, co_await fg_ReadText(_Directory / SignaturePath))
					.f_Wrap()
				;
				if (!FileVerified)
				{
					_Result.m_FileErrors[Path] = FileVerified.f_GetExceptionStr();
					continue;
				}

				Verified[Path];
				++_Result.m_nVerified;
			}

			for (auto const &Entry : _Entries.f_Entries())
			{
				if (!Entry.f_Value().f_IsLink() || _Result.m_FileErrors.f_FindEqual(Entry.f_Key()))
					continue;

				auto *pTarget = _Policy.m_Aliases.f_FindEqual(Entry.f_Key());
				if (!pTarget || *pTarget != Entry.f_Value().m_Target)
					_Result.m_FileErrors[Entry.f_Key()] = "The policy does not allow this link to '{}'"_f << Entry.f_Value().m_Target;
				else if (!Verified.f_FindEqual(CSignaturePolicy::fs_ResolveAlias(Entry.f_Key(), *pTarget)))
					_Result.m_FileErrors[Entry.f_Key()] = "Link target '{}' has no verified signature"_f << *pTarget;
				else
					++_Result.m_nVerified;
			}

			co_return _Result;
		}
	}

	CSignatureVerificationState CSignatureVerificationState::fs_FromConfig(CSignatureVerificationConfig const &_Config)
	{
		return
			{
				.m_Repository = _Config.m_Policy.m_Repository
				, .m_ManifestPath = _Config.m_ManifestPath
				, .m_ProposedManifestPath = _Config.m_ProposedManifestPath
				, .m_SignatureSuffix = _Config.m_Policy.m_SignatureSuffix
			}
		;
	}

	TCOptional<CSignatureVerificationState> CSignatureVerificationState::fs_Read(CStr const &_GitCommonDirectory)
	{
		CStr File = _GitCommonDirectory / gc_StateFile;
		if (!CFile::fs_FileExists(File))
			return {};

		CEJsonSorted const Json = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(File, true), File);

		return CSignatureVerificationState
			{
				.m_Repository = Json["Repository"].f_String()
				, .m_ManifestPath = Json["ManifestPath"].f_String()
				, .m_ProposedManifestPath = Json["ProposedManifestPath"].f_String()
				, .m_SignatureSuffix = Json["SignatureSuffix"].f_String()
			}
		;
	}

	void CSignatureVerificationState::f_Write(CStr const &_GitCommonDirectory) const
	{
		fg_WriteFileIfChanged(_GitCommonDirectory / gc_StateFile, f_ToString());
	}

	CStr CSignatureVerificationState::f_ToString() const
	{
		CEJsonSorted Json(EJsonType_Object);
		Json["Repository"] = m_Repository;
		Json["ManifestPath"] = m_ManifestPath;
		Json["ProposedManifestPath"] = m_ProposedManifestPath;
		Json["SignatureSuffix"] = m_SignatureSuffix;

		return Json.f_ToString();
	}

	// Remove Git variables inherited from a hook that may refer to another repository or index.
	TCFuture<CStr> fg_LaunchGitInWorktree(TCVector<CStr> _Params, CStr _Directory)
	{
		CProcessLaunchActor::CSimpleLaunch Launch("git", _Params, _Directory, CProcessLaunchActor::ESimpleLaunchFlag_GenerateExceptionOnNonZeroExitCode);
		Launch.m_Params.m_Environment = fg_GetSys()->f_Environment();
		Launch.m_Params.m_bMergeEnvironment = false;
		for (auto pName : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX", "GIT_COMMON_DIR"})
			Launch.m_Params.m_Environment.f_Remove(pName);

		TCActor<CProcessLaunchActor> ProcessLaunch = fg_Construct();
		auto Destroy = co_await fg_AsyncDestroy(ProcessLaunch);
		auto Result = co_await (ProcessLaunch(&CProcessLaunchActor::f_LaunchSimple, fg_Move(Launch)) % ("Cannot read the repository in '{}'"_f << _Directory));

		co_return Result.f_GetStdOut();
	}

	CKnownUnsignedBinaries CKnownUnsignedBinaries::fs_FromString(CStr const &_String)
	{
		CKnownUnsignedBinaries Known;
		for (auto const &Line : _String.f_SplitLine<true>())
		{
			if (Line.f_StartsWith("file ") && Line.f_GetLen() == 5 + 64)
				Known.m_Files[Line.f_Extract(5)];
			else if (Line.f_StartsWith("link ") && Line.f_Find(" -> ") > 5)
				Known.m_Links[Line.f_Extract(5)];
			else
				DMibError("Invalid entry '{}' in the list of known unsigned binaries"_f << Line);
		}

		return Known;
	}

	CKnownUnsignedBinaries CKnownUnsignedBinaries::fs_FromExecutable()
	{
		CExeFS ExeFS;
		if (!fg_OpenExeFS(ExeFS))
			return {};

		CFileSystemInterface_VirtualFS Embedded(ExeFS.m_FileSystem);
		if (!Embedded.f_FileExists("KnownUnsignedBinaries", EFileAttrib_Directory))
			return {};

		CStr List;
		for (auto const &File : Embedded.f_FindFiles("KnownUnsignedBinaries/*", EFileAttrib_File))
		{
			auto Data = Embedded.f_ReadFile(File);
			List += CStr((ch8 const *)Data.f_GetArray(), Data.f_GetLen()) + "\n";
		}

		return fs_FromString(List);
	}

	CSignatureTrust CSignatureTrust::fs_Load()
	{
		CSignatureTrust Trust{.m_Roots = CTrustedRoots::fs_ForRepositories(), .m_KnownUnsigned = CKnownUnsignedBinaries::fs_FromExecutable()};

		NCryptography::CHash_SHA256 Digest;
		auto fAdd = [&](void const *_pData, umint _nBytes)
			{
				uint64 nBytes = _nBytes;
				Digest.f_AddData(&nBytes, sizeof(nBytes));
				Digest.f_AddData(_pData, _nBytes);
			}
		;
		for (auto const *pRoots : {&Trust.m_Roots.m_Release, &Trust.m_Roots.m_PostQuantum, &Trust.m_Roots.m_Timestamp})
		{
			fAdd(nullptr, 0);
			for (auto const &Root : *pRoots)
				fAdd(Root.f_GetArray(), Root.f_GetLen());
		}
		for (auto const *pKnown : {&Trust.m_KnownUnsigned.m_Files, &Trust.m_KnownUnsigned.m_Links})
		{
			fAdd(nullptr, 0);
			for (auto const &Known : *pKnown)
				fAdd(Known.f_GetStr(), Known.f_GetLen());
		}
		Trust.m_Digest = Digest.f_GetDigest().f_GetString();

		return Trust;
	}

	bool CSignatureVerificationResult::f_Succeeded() const
	{
		return m_ManifestError.f_IsEmpty() && m_FileErrors.f_IsEmpty();
	}

	// Return worktree violations for quarantine. Throw if verification cannot run.
	auto fg_VerifyRepositorySignatures(CStr _Directory, CSignatureVerificationState _State, CTrustedRoots _Roots, CKnownUnsignedBinaries _KnownUnsigned)
		-> TCFuture<CSignatureVerificationResult>
	{
		auto Capture = co_await (g_CaptureExceptions % ("Cannot verify the signatures of '{}'"_f << _Directory));

		auto Ignored = co_await fg_GetIgnoredFiles(_Directory);
		auto BlockingActor = fg_BlockingActor();
		CSignatureVerificationResult Result;
		CRepositoryEntries Entries;
		{
			auto Read = co_await
				(
					g_Dispatch(BlockingActor) / [_Directory, Ignored]
					{
						TCVector<CStr> Unusable;
						auto Entries = fg_ReadEntries(_Directory, Ignored, Unusable);

						return fg_Tuple(fg_Move(Entries), fg_Move(Unusable));
					}
				)
			;
			Entries = fg_Move(fg_Get<0>(Read));
			Result.m_UnusableFiles = fg_Move(fg_Get<1>(Read));
		}

		for (auto const &Entry : Entries.f_Entries())
			Result.m_Files.f_InsertLast(Entry.f_Key());

		CStr ManifestSignaturePath = _State.m_ManifestPath + _State.m_SignatureSuffix;
		auto *pManifest = Entries.f_FindEqual(_State.m_ManifestPath);
		auto *pManifestSignature = Entries.f_FindEqual(ManifestSignaturePath);

		// Missing trust data must stop verification before quarantine.
		if (pManifest || pManifestSignature)
			_Roots.f_CheckNotEmpty();
		else if (_KnownUnsigned.m_Files.f_IsEmpty())
			DMibError("No signed manifest. MTool has no list of known unsigned binaries");

		if (!Result.m_UnusableFiles.f_IsEmpty())
		{
			Result.m_ManifestError = "Cannot verify paths containing backslashes: {vs}"_f << Result.m_UnusableFiles;
			co_return Result;
		}

		if (!pManifest && !pManifestSignature)
		{
			co_return co_await
				(
					g_Dispatch(BlockingActor) / [=, Result = fg_Move(Result)]() mutable
					{
						fg_VerifyKnownUnsigned(_Directory, Entries, _State, _KnownUnsigned, Result);

						return fg_Move(Result);
					}
				)
			;
		}

		if (!pManifest || !pManifest->f_IsFile() || !pManifestSignature || !pManifestSignature->f_IsFile())
		{
			Result.m_ManifestError = "Both '{}' and '{}' must exist as regular files"_f << _State.m_ManifestPath << ManifestSignaturePath;
			co_return Result;
		}

		// The manifest signature embeds its certificate so verification can precede reading .certificates.
		if (auto Verified = co_await fg_VerifyFile(_Directory / _State.m_ManifestPath, _Roots, {}, true, co_await fg_ReadText(_Directory / ManifestSignaturePath)).f_Wrap(); !Verified)
		{
			Result.m_ManifestError = "The signature of '{}' is not valid: {}"_f << _State.m_ManifestPath << Verified.f_GetExceptionStr();
			co_return Result;
		}

		CSignedManifest Manifest = co_await
			(
				g_Dispatch(BlockingActor) / [=, Result = fg_Move(Result)]() mutable
				{
					CSignedManifest Manifest{.m_Result = fg_Move(Result)};
					try
					{
						Manifest.m_Result.m_SignedPolicy = CFile::fs_ReadStringFromFile(_Directory / _State.m_ManifestPath, true);
						Manifest.m_Policy = CSignaturePolicy::fs_FromString(Manifest.m_Result.m_SignedPolicy);
						if (Manifest.m_Policy.m_Repository != _State.m_Repository)
							DMibError("The manifest names repository '{}', expected '{}'"_f << Manifest.m_Policy.m_Repository << _State.m_Repository);

						Manifest.m_PostQuantumCertificates = fg_ReadPostQuantumCertificates(_Directory, Entries, Manifest.m_Result);
					}
					catch (CException const &_Exception)
					{
						Manifest.m_Result.m_ManifestError = "Invalid manifest '{}': {}"_f << _State.m_ManifestPath << _Exception;
					}

					return Manifest;
				}
			)
		;
		Result = fg_Move(Manifest.m_Result);
		CSignaturePolicy const &Policy = Manifest.m_Policy;
		if (Result.m_ManifestError)
			co_return Result;

		co_return co_await fg_VerifyEntries(_Directory, Entries, Policy, _State, _Roots, Manifest.m_PostQuantumCertificates, fg_Move(Result));
	}

	// Removing execute permission can still leave a shared library loadable. Move rejected entries out of the worktree.
	// A manifest error affects every inspected entry. If a normal move fails, try deleting the source.
	CSignatureQuarantine fg_QuarantineUnverifiedFiles(CStr const &_Directory, CStr const &_GitCommonDirectory, CSignatureVerificationResult const &_Result)
	{
		TCVector<CStr> Files;
		if (_Result.m_ManifestError)
			Files = _Result.m_Files;
		else
		{
			for (auto const &Error : _Result.m_FileErrors.f_Entries())
				Files.f_InsertLast(Error.f_Key());
		}

		CSignatureQuarantine Quarantine{.m_Directory = _GitCommonDirectory / "malterlib/quarantine" / fg_FastRandomID()};
		TCVector<CStr> Left;
		for (auto const &File : Files)
		{
			CStr Source = _Directory / File;
			try
			{
				CStr Destination = Quarantine.m_Directory / File;
				CFile::fs_CreateDirectory(CFile::fs_GetPath(Destination));
				CFile::fs_RenameFile(Source, Destination);
				++Quarantine.m_nMoved;
			}
			catch (CExceptionFile const &)
			{
				try
				{
					CFile::fs_DeleteFile(Source);
					Quarantine.m_Deleted.f_InsertLast(File);
				}
				catch (CExceptionFile const &_Exception)
				{
					Left.f_InsertLast("{}: {}"_f << File << _Exception);
				}
			}
		}

#ifndef DPlatformFamily_Windows
		for (auto const &File : _Result.m_UnusableFiles)
		{
			CStr Destination = Quarantine.m_Directory / "unusable-names" / fg_FastRandomID();
			CFile::fs_CreateDirectory(CFile::fs_GetPath(Destination));
			if (::rename((_Directory + "/" + File).f_GetStr(), Destination.f_GetStr()) == 0)
				++Quarantine.m_nMoved;
			else
				Left.f_InsertLast(File);
		}
#endif

		if (!Left.f_IsEmpty())
			DMibError("Quarantine failed in '{}'. Do not use the unverified files left in place: {vs}"_f << _Directory << Left);

		return Quarantine;
	}

	// Replace embedded certificates with digest references and remove unused files from .certificates.
	void fg_StorePostQuantumCertificates(CStr const &_Directory, CSignatureVerificationConfig const &_Config)
	{
		CSignaturePolicy const &Policy = _Config.m_Policy;
		TCVector<CStr> Unusable;
		auto Entries = fg_ReadEntries(_Directory, {}, Unusable);
		CStr CertificatesDirectory = _Directory / gc_CertificatesDirectory;
		if (Entries.f_FindEqual(gc_CertificatesDirectory))
			DMibError("'{}' is not a directory"_f << CertificatesDirectory);

		TCSet<CStr> Used;
		for (auto const &Entry : Entries.f_Entries())
		{
			// The manifest must verify independently of .certificates.
			if (Entry.f_Key() == _Config.m_ManifestPath || Entry.f_Key() == _Config.m_ProposedManifestPath)
				continue;

			CStr SignaturePath = Entry.f_Key() + Policy.m_SignatureSuffix;
			auto *pSignature = Entries.f_FindEqual(SignaturePath);
			if (!Entry.f_Value().f_IsFile() || !Policy.f_NeedsSignature(Entry.f_Key()) || !pSignature)
				continue;

			if (!pSignature->f_IsFile())
				DMibError("'{}' must be a regular file"_f << SignaturePath);

			CStr File = _Directory / SignaturePath;
			CEJsonSorted Signature = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(File, true), File);
			auto *pPostQuantum = Signature.f_GetMember("PostQuantum", EJsonType_Object);
			if (!pPostQuantum)
				DMibError("'{}' has no post-quantum signature"_f << SignaturePath);

			if (pPostQuantum->f_GetMember("Certificate"))
			{
				auto Certificate = NCryptography::fg_ExtractPostQuantumCertificate(Signature);
				CStr Name = NCryptography::CHash_SHA512::fs_DigestFromData(Certificate).f_GetString().f_Left(32) + ".crt";
				fg_WriteFileIfChanged(CertificatesDirectory / Name, CStr((ch8 const *)Certificate.f_GetArray(), Certificate.f_GetLen()));
				fg_WriteFileIfChanged(File, Signature.f_ToString());
				Used[Name];
			}
			else
			{
				auto const &Digest = (*pPostQuantum)["CertificateDigest"].f_Binary();
				CStr Text;
				for (umint iByte = 0; iByte < 16 && iByte < Digest.f_GetLen(); ++iByte)
					Text += "{nfh,sj2,sf0}"_f << Digest[iByte];
				Used[Text + ".crt"];
			}
		}

		for (auto const &Entry : Entries.f_Entries())
		{
			CStr Prefix = CStr(gc_CertificatesDirectory) + "/";
			if (Entry.f_Key().f_StartsWith(Prefix) && !Used.f_FindEqual(Entry.f_Key().f_Extract(Prefix.f_GetLen())))
				CFile::fs_DeleteFile(_Directory / Entry.f_Key());
		}
	}

	// Check the proposed policy before signing it, even if the repository still contains an older manifest.
	auto fg_VerifyRepositoryFiles(CStr _Directory, CSignatureVerificationConfig _Config, CTrustedRoots _Roots) -> TCFuture<CSignatureVerificationResult>
	{
		auto Capture = co_await (g_CaptureExceptions % ("Cannot verify the files of '{}'"_f << _Directory));

		_Roots.f_CheckNotEmpty();
		auto Ignored = co_await fg_GetIgnoredFiles(_Directory);
		auto BlockingActor = fg_BlockingActor();
		auto Read = co_await
			(
				g_Dispatch(BlockingActor) / [_Directory, Ignored]
				{
					CSignatureVerificationResult Result;
					auto Entries = fg_ReadEntries(_Directory, Ignored, Result.m_UnusableFiles);
					auto Certificates = fg_ReadPostQuantumCertificates(_Directory, Entries, Result);
					if (!Result.m_UnusableFiles.f_IsEmpty())
						Result.m_ManifestError = "Cannot verify paths containing backslashes: {vs}"_f << Result.m_UnusableFiles;

					return fg_Tuple(fg_Move(Entries), fg_Move(Certificates), fg_Move(Result));
				}
			)
		;

		co_return co_await fg_VerifyEntries
			(
				_Directory
				, fg_Move(fg_Get<0>(Read))
				, _Config.m_Policy
				, CSignatureVerificationState::fs_FromConfig(_Config)
				, _Roots
				, fg_Move(fg_Get<1>(Read))
				, fg_Move(fg_Get<2>(Read))
			)
		;
	}
}
