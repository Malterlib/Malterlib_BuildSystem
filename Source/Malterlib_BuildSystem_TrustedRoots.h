// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Container/Vector>
#include <Mib/String/String>

namespace NMib::NBuildSystem
{
	enum class ETrustedRoot : uint32
	{
		mc_Release
		, mc_PostQuantum
		, mc_Timestamp
	};

	struct CTrustedRootFile
	{
		ETrustedRoot m_Type = ETrustedRoot::mc_Release;
		NStr::CStr m_Path; // Empty for embedded roots
		NStr::CStr m_Name;
		NContainer::CByteVector m_Certificate;
	};

	// PEM trust anchors grouped by purpose.
	struct CTrustedRoots
	{
		static auto fs_FromFiles(NContainer::TCVector<NStr::CStr> const &_Release, NContainer::TCVector<NStr::CStr> const &_PostQuantum, NContainer::TCVector<NStr::CStr> const &_Timestamp)
			-> CTrustedRoots
		;
		static CTrustedRoots fs_ForRepositories();

		void f_CheckNotEmpty() const;

		NContainer::TCVector<NContainer::CByteVector> m_Release;
		NContainer::TCVector<NContainer::CByteVector> m_PostQuantum;
		NContainer::TCVector<NContainer::CByteVector> m_Timestamp;
	};

	NStr::CStr fg_GetMalterlibUserDirectory();
	NContainer::TCVector<CTrustedRootFile> fg_GetTrustedRootFiles();
	NContainer::CByteVector fg_ReadCertificateFile(NStr::CStr const &_File);
}
