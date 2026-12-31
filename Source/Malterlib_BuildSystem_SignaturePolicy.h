// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Container/Map>
#include <Mib/Container/Vector>
#include <Mib/Encoding/EJson>
#include <Mib/String/String>

namespace NMib::NBuildSystem
{
	// The signed manifest stores this policy. The build system supplies the paths to the manifest and proposal separately.
	struct CSignaturePolicy
	{
		static CSignaturePolicy fs_FromString(NStr::CStr const &_String);
		static NStr::CStr fs_ResolveAlias(NStr::CStr const &_Path, NStr::CStr const &_Target);

		auto operator <=> (CSignaturePolicy const &_Right) const noexcept = default;

		NStr::CStr f_ToString() const;
		void f_Check() const;
		bool f_NeedsSignature(NStr::CStr const &_Path) const;

		NStr::CStr m_Repository;
		NContainer::TCVector<NStr::CStr> m_Include;
		NContainer::TCVector<NStr::CStr> m_Exclude;
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_Aliases; // Link path to literal target
		NStr::CStr m_SignatureSuffix;
		bool m_bRequireTimestamp = true;
	};

	struct CSignatureVerificationConfig
	{
		static CSignatureVerificationConfig fs_FromJson(NEncoding::CEJsonSorted const &_Json, NStr::CStr const &_Repository);

		CSignaturePolicy m_Policy;
		NStr::CStr m_ManifestPath;
		NStr::CStr m_ProposedManifestPath;
	};

	bool fg_WriteFileIfChanged(NStr::CStr const &_File, NStr::CStr const &_Contents);
	bool fg_WriteProposedSignaturePolicy(NStr::CStr const &_RepositoryDirectory, CSignatureVerificationConfig const &_Config);
}
