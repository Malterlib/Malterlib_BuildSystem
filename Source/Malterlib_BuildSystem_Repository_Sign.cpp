// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem_Repository.h"
#include "Malterlib_BuildSystem_RepositorySignatures.h"

#include <Mib/Concurrency/AsyncDestroy>

namespace NMib::NBuildSystem
{
	using namespace NRepository;

	CStr fg_DescribeSignatureErrors(CSignatureVerificationResult const &_Result)
	{
		CStr Errors = _Result.m_ManifestError;
		for (auto const &Error : _Result.m_FileErrors.f_Entries())
			fg_AddStrSep(Errors, "'{}': {}"_f << Error.f_Key() << Error.f_Value(), "\n");

		return Errors;
	}

	// Skip automatic quarantine while repo-sign checks the new files against the proposed policy.
	bool CBuildSystem::f_IsSigningRepositories() const
	{
		return mp_bSigningRepositories;
	}

	auto CBuildSystem::f_Action_Repository_Sign(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, TCVector<CStr> const &_SignCommand) -> TCUnsafeFuture<ERetry>
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		mp_bSigningRepositories = true;
		CGenerateEphemeralState GenerateState;
		if (ERetry Retry = co_await fp_GeneratePrepare(_GenerateOptions, GenerateState, nullptr); Retry != ERetry_None)
			co_return Retry;

		CFilteredRepos FilteredRepositories = co_await fg_GetFilteredRepos(_Filter, *this, mp_Data, EGetRepoFlag::mc_None);
		auto Trust = CSignatureTrust::fs_Load();

		umint nRepositories = 0;
		for (auto &Repos : FilteredRepositories.m_FilteredRepositories)
		{
			for (auto *pRepo : Repos)
			{
				if (!pRepo->m_SignatureVerification)
					continue;

				++nRepositories;
				auto const &Config = *pRepo->m_SignatureVerification;
				CStr Directory = pRepo->m_Location;
				CStr Name = fg_RelativeToBase(Directory, f_GetBaseDir());

				// Only the committed proposal is eligible for signing. The working copy may contain unreviewed changes.
				CStr Proposed = co_await
					(
						fg_LaunchGitInWorktree({"show", "HEAD:" + Config.m_ProposedManifestPath}, Directory)
						% ("Cannot read the proposal for {} at HEAD:{}. Write and commit it before copying new binaries."_f << Name << Config.m_ProposedManifestPath)
					)
				;
				if (Proposed != Config.m_Policy.f_ToString())
				{
					CStr Difference = co_await fg_LaunchGitInWorktree({"diff", "HEAD", "--", Config.m_ProposedManifestPath}, Directory);
					co_return DMibErrorInstance
						(
							"The proposal at HEAD:{} for {} differs from the build policy. Commit the updated proposal before copying new binaries.\n{}"_f
							<< Config.m_ProposedManifestPath
							<< Name
							<< Difference
						)
					;
				}

				fg_StorePostQuantumCertificates(Directory, Config);
				auto Files = co_await fg_VerifyRepositoryFiles(Directory, Config, Trust.m_Roots);
				if (!Files.f_Succeeded())
					co_return DMibErrorInstance("Verification failed for {}. The manifest was not signed.\n{}"_f << Name << fg_DescribeSignatureErrors(Files));

				CStr Manifest = Directory / Config.m_ManifestPath;
				CStr SignatureFile = Manifest + Config.m_Policy.m_SignatureSuffix;
				if (CFile::fs_FileExists(SignatureFile))
					CFile::fs_DeleteFile(SignatureFile);
				fg_WriteFileIfChanged(Manifest, Proposed);
				co_await fg_LaunchSignCommand(_SignCommand, {"--output", SignatureFile}, Manifest);

				auto Result = co_await fg_VerifyRepositorySignatures(Directory, CSignatureVerificationState::fs_FromConfig(Config), Trust.m_Roots, Trust.m_KnownUnsigned);
				if (!Result.f_Succeeded())
					co_return DMibErrorInstance("Verification failed for {} after signing.\n{}"_f << Name << fg_DescribeSignatureErrors(Result));

				f_OutputConsole("{}: Signed the manifest and verified {} files and links\n"_f << Name << Result.m_nVerified, false);
			}
		}

		if (!nRepositories)
			co_return DMibErrorInstance("No selected repository defines Repository.SignatureVerification");

		co_return ERetry_None;
	}
}
