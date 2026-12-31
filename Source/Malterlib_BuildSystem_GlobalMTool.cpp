// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_TrustedRoots.h"

#include <Mib/Process/Platform>

namespace NMib::NBuildSystem
{
	namespace
	{
		CTime fg_GetBuildTime(CStr const &_Executable)
		{
			NMib::NProcess::CVersionInfo VersionInfo;
			NProcess::NPlatform::fg_Process_GetVersionInfo(_Executable, VersionInfo);

			return VersionInfo.m_BuildTime;
		}

		// Keep the newer build and return its build time. Store that time as the modification time
		// so the next install can skip reading version information from the installed executable.
		CTime fg_InstallBinaries(CStr const &_SourceDirectory, CStr const &_DestinationDirectory)
		{
			CStr const &SourceDirectory = _SourceDirectory;
			CStr MainFile = "MTool" + CFile::mc_ExecutableExtension;
			CStr MainDestinationExecutable = _DestinationDirectory / MainFile;
			CTime BuildTime = fg_GetBuildTime(SourceDirectory / MainFile);

			if (CFile::fs_FileExists(MainDestinationExecutable))
			{
				if (CFile::fs_GetWriteTime(MainDestinationExecutable) == BuildTime)
					return BuildTime;

				CTime InstalledBuildTime = fg_GetBuildTime(MainDestinationExecutable);
				if (InstalledBuildTime.f_IsValid() && (!BuildTime.f_IsValid() || InstalledBuildTime >= BuildTime))
				{
					CFile::fs_SetWriteTime(MainDestinationExecutable, InstalledBuildTime);
					return InstalledBuildTime;
				}
			}

			CFile::fs_CreateDirectory(_DestinationDirectory);

			auto fTryCopy = [&](CStr const &_FileName)
				{
					auto SourceFile = SourceDirectory / _FileName;

					if (!CFile::fs_FileExists(SourceFile))
						return;

					// LFS transfer agents run the installed MTool while an update installs a new one, so a file is replaced whole
					// instead of rewritten in place; a running executable is moved aside as <file>~<ID>.TMP on Windows
					if (!(CFile::fs_GetAttributesOnLink(SourceFile) & EFileAttrib_Link))
					{
						auto DestinationFile = _DestinationDirectory / _FileName;
						CStr TemporaryFile = "{}~{}.TMP"_f << DestinationFile << fg_FastRandomID();
						auto CleanupTemporary = g_OnScopeExit / [&]
							{
								if (CFile::fs_FileExists(TemporaryFile))
									CFile::fs_DeleteFile(TemporaryFile);
							}
						;

						CFile::fs_CopyFileDiff(SourceFile, TemporaryFile, true);
						CFile::fs_AtomicReplaceFile(TemporaryFile, DestinationFile);
						return;
					}

					CFile::fs_DiffCopyFileOrDirectory
						(
							SourceFile
							, _DestinationDirectory / _FileName
							, [&](CFile::EDiffCopyChange _Change, CStr const &_Source, CStr const &_Destination, CStr const &_Link)
							{
								return CFile::EDiffCopyChangeAction_Perform;
							}
						)
					;
				}
			;

			fTryCopy("MalterlibHelper" + CFile::mc_ExecutableExtension);
#if defined(DPlatformFamily_macOS)
			fTryCopy("MalterlibOverrideMalloc.dylib");
#endif
			fTryCopy("mib" + CFile::mc_ExecutableExtension);
			fTryCopy("bsdtar" + CFile::mc_ExecutableExtension);
			fTryCopy("zstd" + CFile::mc_ExecutableExtension);
			fTryCopy("Bootstrap.version");

			// Copy MTool last so an interrupted copy of its dependencies is retried.
			fTryCopy(MainFile);
			CFile::fs_SetAttributes(MainDestinationExecutable, CFile::fs_GetAttributes(MainDestinationExecutable) | EFileAttrib_Executable);
			if (BuildTime.f_IsValid())
				CFile::fs_SetWriteTime(MainDestinationExecutable, BuildTime);

			return BuildTime;
		}
	}

	TCFuture<void> CBuildSystem::f_SetupGlobalMTool() const
	{
		if (mp_bGlobalMToolAlreadySetup.f_Load())
			co_return {};

		auto Subscription = co_await mp_SetupGlobalMToolSequencer.f_Sequence();

		if (mp_bGlobalMToolAlreadySetup.f_Load())
			co_return {};

		auto BlockingActorCheckout = fg_BlockingActor();
		co_await BlockingActorCheckout.f_Actor().f_Bind<fg_InstallBinaries>(CFile::fs_GetProgramDirectory(), fg_GetMalterlibUserDirectory() / "bin");

		mp_bGlobalMToolAlreadySetup.f_Exchange(true);

		co_return {};
	}

	TCFuture<void> CBuildSystem::f_SetupBootstrapMTool() const
	{
		if (mp_bBootstrapMToolAlreadySetup.f_Load())
			co_return {};

		auto Subscription = co_await mp_SetupGlobalMToolSequencer.f_Sequence();

		if (mp_bBootstrapMToolAlreadySetup.f_Load())
			co_return {};

		auto BlockingActorCheckout = fg_BlockingActor();
		co_await
			(
				g_Dispatch(BlockingActorCheckout) / []
				{
					CStr SourceDirectory = CFile::fs_GetProgramDirectory();
					CStr BootstrapVersion = CFile::fs_ReadStringFromFile(SourceDirectory / "Bootstrap.version", true).f_Trim();
					fg_InstallBinaries(SourceDirectory, fg_GetMalterlibUserDirectory() / ("bootstrap/{}"_f << BootstrapVersion));
				}
			)
		;

		mp_bBootstrapMToolAlreadySetup.f_Exchange(true);

		co_return {};
	}

	// Return the path to the newest installed verifier seen by this command across bootstrap versions.
	TCFuture<CStr> CBuildSystem::f_InstallSignatureVerifier(CStr _SourceDirectory) const
	{
		auto Subscription = co_await mp_SetupGlobalMToolSequencer.f_Sequence();

		auto BlockingActorCheckout = fg_BlockingActor();
		auto Installed = co_await
			(
				g_Dispatch(BlockingActorCheckout) / [_SourceDirectory]
				{
					CStr Version = CStr::fs_ToStr(mc_MToolVersion);
					if (CStr File = _SourceDirectory / "Bootstrap.version"; CFile::fs_FileExists(File))
						Version = CFile::fs_ReadStringFromFile(File, true).f_Trim();

					CStr Directory = fg_GetMalterlibUserDirectory() / "bootstrap" / Version;
					CTime BuildTime = fg_InstallBinaries(_SourceDirectory, Directory);

					return CSignatureVerifier{.m_File = Directory / ("MTool" + CFile::mc_ExecutableExtension), .m_BuildTime = BuildTime};
				}
			)
		;

		// Skip only the redundant install in f_SetupBootstrapMTool. A later call to f_InstallSignatureVerifier can install from this directory again.
		if (_SourceDirectory == CFile::fs_GetProgramDirectory())
			mp_bBootstrapMToolAlreadySetup.f_Exchange(true);

		if (!mp_SignatureVerifier.m_File || (Installed.m_BuildTime.f_IsValid() && Installed.m_BuildTime > mp_SignatureVerifier.m_BuildTime))
			mp_SignatureVerifier = Installed;

		co_return mp_SignatureVerifier.m_File;
	}

	TCFuture<CStr> CBuildSystem::f_GetSignatureVerifier() const
	{
		auto Subscription = co_await mp_SetupGlobalMToolSequencer.f_Sequence();

		co_return mp_SignatureVerifier.m_File;
	}
}
