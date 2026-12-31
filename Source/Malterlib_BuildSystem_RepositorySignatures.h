// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_BuildSystem_SignaturePolicy.h"
#include "Malterlib_BuildSystem_TrustedRoots.h"

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Container/Set>
#include <Mib/Storage/Optional>

namespace NMib::NBuildSystem
{
	// Keep the repository identity and manifest paths in the common Git directory so they survive a checkout.
	// Only the signed manifest supplies the policy for verification.
	struct CSignatureVerificationState
	{
		static CSignatureVerificationState fs_FromConfig(CSignatureVerificationConfig const &_Config);
		static NStorage::TCOptional<CSignatureVerificationState> fs_Read(NStr::CStr const &_GitCommonDirectory);

		void f_Write(NStr::CStr const &_GitCommonDirectory) const;
		NStr::CStr f_ToString() const;

		NStr::CStr m_Repository;
		NStr::CStr m_ManifestPath = ".manifest.json";
		NStr::CStr m_ProposedManifestPath = ".manifest.proposed.json";
		NStr::CStr m_SignatureSuffix = ".signature.json";
	};

	// Entries from ListUnsignedBinaries.sh for checkouts without a signed manifest.
	struct CKnownUnsignedBinaries
	{
		static CKnownUnsignedBinaries fs_FromString(NStr::CStr const &_String);
		static CKnownUnsignedBinaries fs_FromExecutable();

		NContainer::TCSet<NStr::CStr> m_Files; // SHA-256 digests in lower case hexadecimal
		NContainer::TCSet<NStr::CStr> m_Links; // <path> -> <target>
	};

	// Load the roots and known unsigned entries before an update can replace the executable that contains them.
	struct CSignatureTrust
	{
		static CSignatureTrust fs_Load();

		CTrustedRoots m_Roots;
		CKnownUnsignedBinaries m_KnownUnsigned;
		NStr::CStr m_Digest;
	};

	struct CSignatureVerificationResult
	{
		bool f_Succeeded() const;

		NStr::CStr m_ManifestError;                             // Quarantine applies to all inspected entries if this is set
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_FileErrors; // By path in the repository
		NContainer::TCVector<NStr::CStr> m_Files;               // Inspected files and links with usable names
		NContainer::TCVector<NStr::CStr> m_UnusableFiles;       // Names containing backslashes require separate handling on POSIX
		NStr::CStr m_SignedPolicy;                              // Empty for known unsigned files
		umint m_nVerified = 0;
	};

	struct CSignatureQuarantine
	{
		NStr::CStr m_Directory;
		NContainer::TCVector<NStr::CStr> m_Deleted; // Files deleted after a failed move
		umint m_nMoved = 0;
	};

	auto fg_VerifyRepositorySignatures(NStr::CStr _Directory, CSignatureVerificationState _State, CTrustedRoots _Roots, CKnownUnsignedBinaries _KnownUnsigned)
		-> NConcurrency::TCFuture<CSignatureVerificationResult>
	;
	NConcurrency::TCFuture<NStr::CStr> fg_LaunchGitInWorktree(NContainer::TCVector<NStr::CStr> _Params, NStr::CStr _Directory);
	NConcurrency::TCFuture<bool> fg_VerifyRepositoryInDirectory(NStr::CStr _Directory, NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> _fOutputConsole);
	auto fg_VerifyRepositoryFiles(NStr::CStr _Directory, CSignatureVerificationConfig _Config, CTrustedRoots _Roots) -> NConcurrency::TCFuture<CSignatureVerificationResult>;
	void fg_StorePostQuantumCertificates(NStr::CStr const &_Directory, CSignatureVerificationConfig const &_Config);
	NStr::CStr fg_DescribeSignatureErrors(CSignatureVerificationResult const &_Result);
	CSignatureQuarantine fg_QuarantineUnverifiedFiles(NStr::CStr const &_Directory, NStr::CStr const &_GitCommonDirectory, CSignatureVerificationResult const &_Result);
}
