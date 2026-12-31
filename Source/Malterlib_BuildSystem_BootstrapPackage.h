// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_BuildSystem_TrustedRoots.h"

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Container/Map>
#include <Mib/Container/Vector>
#include <Mib/String/String>

namespace NMib::NBuildSystem::NBootstrapPackage
{
	struct CIdentity
	{
		auto operator <=> (CIdentity const &_Right) const noexcept = default;

		NStr::CStr m_Version;
		NStr::CStr m_Platform;
		NStr::CStr m_Architecture;
	};

	// The detached signatures cover the exact bytes of the serialized file list.
	struct CContents
	{
		static CContents fs_FromString(NStr::CStr const &_String);
		static CContents fs_FromDirectory(NStr::CStr const &_Directory, NContainer::TCVector<NStr::CStr> const &_Files, CIdentity const &_Identity);

		NStr::CStr f_ToString() const;

		CIdentity m_Identity;
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_Files;   // File name to SHA-512 digest in lowercase hexadecimal
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_Aliases; // Symbolic link name to target file name
	};

	NContainer::TCVector<NStr::CStr> fg_GetSignedContentsFileNames();
	NConcurrency::TCFuture<void> fg_VerifyArchive(NStr::CStr _Archive, CIdentity _Identity, CTrustedRoots _Roots);
}
