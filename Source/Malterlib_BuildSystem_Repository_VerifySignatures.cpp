// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem_Repository.h"
#include "Malterlib_BuildSystem_RepositorySignatures.h"

#include <Mib/Concurrency/AsyncDestroy>

namespace NMib::NBuildSystem
{
	using namespace NRepository;

	namespace
	{
		CStr fg_GetCommonDirectory(CStr const &_Directory)
		{
			return fg_GetGitCommonDir(fg_GetGitDataDir(_Directory, {}), {});
		}

		// Each worktree has its own index and verification record. Unstaged edits leave the index unchanged.
		CStr fg_GetVerifiedFile(CStr const &_Directory)
		{
			return fg_GetGitDataDir(_Directory, {}) / "malterlib-verified-signatures";
		}

		CStr fg_GetVerifiedContents(CStr const &_Index, CSignatureVerificationState const &_State, CSignatureTrust const &_Trust)
		{
			auto Digest = NCryptography::CHash_SHA256::fs_DigestFromData(_Index.f_GetStr(), _Index.f_GetLen());

			return "{}\n{}\n{}"_f << Digest.f_GetString() << _Trust.m_Digest << _State.f_ToString();
		}

		TCFuture<CStr> fg_GetIndex(CStr _Directory)
		{
			// Include skip-worktree tags so changes to a sparse checkout invalidate the record.
			return fg_LaunchGitInWorktree({"ls-files", "--stage", "-t"}, _Directory);
		}

		// Return the signed policy, an empty string for known unsigned files, or no value after quarantine.
		auto fg_VerifyAndQuarantine
			(
				CStr _Directory
				, CStr _Name
				, CSignatureVerificationState _State
				, TCSharedPointer<CSignatureTrust const> _pTrust
				, CBuildSystem::FOutputConsole _fOutputConsole
			)
			-> TCFuture<TCOptional<CStr>>
		{
			auto Capture = co_await g_CaptureExceptions;

			auto BlockingActor = fg_BlockingActor();
			co_await
				(
					g_Dispatch(BlockingActor) / [_Directory]
					{
						CStr VerifiedFile = fg_GetVerifiedFile(_Directory);
						if (CFile::fs_FileExists(VerifiedFile))
							CFile::fs_DeleteFile(VerifiedFile);
					}
				)
			;

			// Read the index first to avoid caching this result against a later checkout.
			CStr Index = co_await fg_GetIndex(_Directory);
			auto Result = co_await fg_VerifyRepositorySignatures(_Directory, _State, _pTrust->m_Roots, _pTrust->m_KnownUnsigned);
			if (Result.f_Succeeded())
			{
				// A missing tracked file can reappear without an index change.
				CStr Missing = co_await fg_LaunchGitInWorktree({"ls-files", "--deleted"}, _Directory);
				if (Missing.f_IsEmpty())
				{
					co_await
						(
							g_Dispatch(BlockingActor) / [=]
							{
								fg_WriteFileIfChanged(fg_GetVerifiedFile(_Directory), fg_GetVerifiedContents(Index, _State, *_pTrust));
							}
						)
					;
				}

				_fOutputConsole("{}: Verified {} files and links{}\n"_f << _Name << Result.m_nVerified << (Result.m_SignedPolicy ? "" : " against the embedded list"), false);
				co_return Result.m_SignedPolicy;
			}

			if (Result.m_ManifestError)
				_fOutputConsole("{}: Repository verification failed. {}\n"_f << _Name << Result.m_ManifestError, true);
			for (auto const &Error : Result.m_FileErrors.f_Entries())
				_fOutputConsole("{}: Verification failed for '{}'. {}\n"_f << _Name << Error.f_Key() << Error.f_Value(), true);

			auto Quarantine = co_await
				(
					g_Dispatch(BlockingActor) / [_Directory, Result]
					{
						return fg_QuarantineUnverifiedFiles(_Directory, fg_GetCommonDirectory(_Directory), Result);
					}
				)
			;
			_fOutputConsole("{}: Moved {} files and links to '{}'\n"_f << _Name << Quarantine.m_nMoved << Quarantine.m_Directory, true);
			if (!Quarantine.m_Deleted.f_IsEmpty())
				_fOutputConsole("{}: Deleted {vs} because the move to quarantine failed\n"_f << _Name << Quarantine.m_Deleted, true);

			co_return {};
		}
	}

	void CBuildSystem::f_SetSignatureTrust(TCSharedPointer<CSignatureTrust const> const &_pTrust)
	{
		mp_pSignatureTrust = _pTrust;
	}

	TCSharedPointer<CSignatureTrust const> const &CBuildSystem::f_GetSignatureTrust() const
	{
		return mp_pSignatureTrust;
	}

	// Read trust data and install the verifier before an update can replace the running MTool on disk.
	DMibRunsToCompletion TCUnsafeFuture<void> NRepository::fg_PrepareSignatureVerification(CBuildSystem &_BuildSystem, TCVector<TCMap<CStr, CReposLocation>> const &_Repos)
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		TCMap<CStr, CSignatureVerificationState> States;
		bool bVerify = false;
		for (auto &Repos : _Repos)
		{
			for (auto &ReposLocation : Repos)
			{
				for (auto &Repo : ReposLocation.m_Repositories)
				{
					bool bCloned = CFile::fs_FileExists(Repo.m_Location / ".git");
					if (Repo.m_SignatureVerification)
					{
						bVerify = true;
						if (bCloned)
							States[fg_GetCommonDirectory(Repo.m_Location)] = CSignatureVerificationState::fs_FromConfig(*Repo.m_SignatureVerification);
					}
					else if (bCloned && CSignatureVerificationState::fs_Read(fg_GetCommonDirectory(Repo.m_Location)))
						bVerify = true;
				}
			}
		}

		if (!bVerify)
			co_return {};

		_BuildSystem.f_SetSignatureTrust(fg_Construct(CSignatureTrust::fs_Load()));

		co_await _BuildSystem.f_SetupGlobalMTool();
		CStr Verifier = co_await _BuildSystem.f_InstallSignatureVerifier(CFile::fs_GetProgramDirectory());
		for (auto const &State : States.f_Entries())
		{
			State.f_Value().f_Write(State.f_Key());
			fg_WriteFileIfChanged(State.f_Key() / "malterlib/signature-verifier", Verifier + "\n");
		}

		co_return {};
	}

	DMibRunsToCompletion TCUnsafeFuture<void> NRepository::fg_VerifyUpdatedRepository(CBuildSystem &_BuildSystem, CRepository const &_Repo)
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		auto pTrust = _BuildSystem.f_GetSignatureTrust();
		if (!pTrust || _BuildSystem.f_IsSigningRepositories() || !CFile::fs_FileExists(_Repo.m_Location / ".git"))
			co_return {};

		CStr CommonDirectory = fg_GetCommonDirectory(_Repo.m_Location);
		TCOptional<CSignatureVerificationState> State;
		if (_Repo.m_SignatureVerification)
		{
			// New clones had no Git directory during preparation.
			State = CSignatureVerificationState::fs_FromConfig(*_Repo.m_SignatureVerification);
			State->f_Write(CommonDirectory);
			fg_WriteFileIfChanged(CommonDirectory / "malterlib/signature-verifier", co_await _BuildSystem.f_GetSignatureVerifier() + "\n");
		}
		else
			State = CSignatureVerificationState::fs_Read(CommonDirectory);

		if (!State)
			co_return {};

		CStr Index = co_await fg_GetIndex(_Repo.m_Location);
		if (Index.f_IsEmpty())
			co_return {}; // Nothing is checked out yet

		CStr VerifiedFile = fg_GetVerifiedFile(_Repo.m_Location);
		if (!CFile::fs_FileExists(VerifiedFile) || CFile::fs_ReadStringFromFile(VerifiedFile, true) != fg_GetVerifiedContents(Index, *State, *pTrust))
		{
			CStr Name = fg_RelativeToBase(_Repo.m_Location, _BuildSystem.f_GetBaseDir());
			auto Policy = co_await fg_VerifyAndQuarantine
				(
					_Repo.m_Location
					, Name
					, *State
					, pTrust
					, [pBuildSystem = &_BuildSystem](CStr const &_Output, bool _bError)
					{
						pBuildSystem->f_OutputConsole(_Output, _bError);
					}
				)
			;
			if (!Policy)
				co_return DMibErrorInstance("Repository verification failed for '{}'"_f << Name);
		}

		if (_Repo.m_bBootstrapSource && CFile::fs_FileExists(_Repo.m_Location / ("MTool" + CFile::mc_ExecutableExtension)))
		{
			CStr Verifier = co_await _BuildSystem.f_InstallSignatureVerifier(_Repo.m_Location);
			fg_WriteFileIfChanged(CommonDirectory / "malterlib/signature-verifier", Verifier + "\n");
		}

		co_return {};
	}

	// Git hooks use the saved settings so verification does not depend on loading a build system.
	TCFuture<bool> fg_VerifyRepositoryInDirectory(CStr _Directory, TCFunction<void (CStr const &_Output, bool _bError)> _fOutputConsole)
	{
		auto Capture = co_await g_CaptureExceptions;

		auto State = CSignatureVerificationState::fs_Read(fg_GetCommonDirectory(_Directory));
		if (!State)
			co_return DMibErrorInstance("Cannot use --root for '{}' without saved Repository.SignatureVerification settings"_f << _Directory);

		auto Policy = co_await fg_VerifyAndQuarantine(_Directory, _Directory, *State, fg_Construct(CSignatureTrust::fs_Load()), _fOutputConsole);

		co_return !!Policy;
	}

	auto CBuildSystem::f_Action_Repository_VerifySignatures(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, bool _bRequireClean) -> TCUnsafeFuture<ERetry>
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		CGenerateEphemeralState GenerateState;
		if (ERetry Retry = co_await fp_GeneratePrepare(_GenerateOptions, GenerateState, nullptr); Retry != ERetry_None)
			co_return Retry;

		CFilteredRepos FilteredRepositories = co_await fg_GetFilteredRepos(_Filter, *this, mp_Data, EGetRepoFlag::mc_None);

		CGitLaunches Launches{f_GetGitLaunchOptions("repo-verify-signatures"), "Verifying signatures"};
		auto DestroyLaunchs = co_await co_await Launches.f_Init();

		TCSharedPointer<CSignatureTrust const> pTrust = fg_Construct(CSignatureTrust::fs_Load());
		umint nRepositories = 0;
		TCVector<CStr> Failed;
		for (auto &Repos : FilteredRepositories.m_FilteredRepositories)
		{
			for (auto *pRepo : Repos)
			{
				auto &Repo = *pRepo;
				CStr Name = fg_RelativeToBase(Repo.m_Location, f_GetBaseDir());
				CStr CommonDirectory = fg_GetRepositoryDynamicInfo(Repo).m_CommonDir;

				CSignatureVerificationState State{.m_Repository = Repo.m_Identity};
				if (Repo.m_SignatureVerification)
				{
					State = CSignatureVerificationState::fs_FromConfig(*Repo.m_SignatureVerification);
					State.f_Write(CommonDirectory);
				}
				else if (auto Written = CSignatureVerificationState::fs_Read(CommonDirectory))
					State = *Written;
				else if (!CFile::fs_FileExists(Repo.m_Location / State.m_ManifestPath) || !CFile::fs_FileExists(Repo.m_Location / (State.m_ManifestPath + State.m_SignatureSuffix)))
					continue; // A manifest name alone can match an unrelated file.

				++nRepositories;
				if (_bRequireClean)
				{
					auto Changes = co_await fg_GetLocalFileChanges(Launches, Repo, true);
					if (!Changes.f_IsEmpty())
					{
						f_OutputConsole("{}: Local changes include '{}'\n"_f << Name << Changes[0].m_File, true);
						Failed.f_InsertLast(Name);
						continue;
					}
				}

				auto Policy = co_await fg_VerifyAndQuarantine(Repo.m_Location, Name, State, pTrust, mp_fOutputConsole);
				if (!Policy)
					Failed.f_InsertLast(Name);
				else if (*Policy && Repo.m_SignatureVerification && *Policy != Repo.m_SignatureVerification->m_Policy.f_ToString())
					f_OutputConsole("{}: The signed policy differs from the build system's policy\n"_f << Name, false);
			}
		}

		if (!Failed.f_IsEmpty())
			co_return DMibErrorInstance("Repository verification failed for {vs}"_f << Failed);

		if (!nRepositories)
			f_OutputConsole("No repository has signatures to verify\n", false);

		co_return ERetry_None;
	}
}
