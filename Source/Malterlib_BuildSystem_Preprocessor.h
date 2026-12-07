// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/BuildSystem/Registry>

#include "Malterlib_BuildSystem_Find.h"
#include "Malterlib_BuildSystem_Condition.h"

namespace NMib::NBuildSystem
{
	struct CBuildSystemPreprocessorValues
	{
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_Values;
		NContainer::TCMap<NStr::CStr, CFilePosition> m_Unresolvable; // Positions of unsupported user settings assignments
		NContainer::TCSet<NStr::CStr> m_External;                    // Generator and environment values take precedence over user settings
	};

	struct CBuildSystemPreprocessorDecision
	{
		CCondition m_Condition;
		CFilePosition m_Position;
		NStr::CStr m_File;
		bool m_bImport = false;
		bool m_bIncluded = false;
	};

	struct CBuildSystemPreprocessor
	{
		CBuildSystemPreprocessor
			(
				CBuildSystemRegistry &_ResultRegistry
				, NContainer::TCMap<NStr::CStr, NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256>> &_SourceFiles
				, CFindCache const &_FindCache
				, CBuildSystemPreprocessorValues const &_Values
				, CStringCache &_StringCache
				, NContainer::TCVector<CBuildSystemPreprocessorDecision> *o_pDecisions = nullptr
			)
		;

		void f_ReadFile(NStr::CStr const &_Path);
		NStr::CStr const &f_GetFileLocation();

	private:
		struct CError
		{
			CBuildSystemRegistry *m_pRootRegistry;
			NStr::CStr m_Error;
		};

		static void fsp_ThrowError(CBuildSystemRegistry const &_Registry, NStr::CStr const &_Error);
		void fp_HandleIncludes(CBuildSystemRegistry &_Registry, NStr::CStr const &_Path, NContainer::TCVector<CError> &o_Errors);
		void fp_FindFilesRecursive(CBuildSystemRegistry &_Registry, NContainer::TCVector<NStr::CStr> &o_Files, NStr::CStr const &_Path, NStr::CStr const &_ToFind);

		CBuildSystemRegistry &mp_ResultRegistry;
		NContainer::TCMap<NStr::CStr, NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256>> &mp_SourceFiles;
		CFindCache const &mp_FindCache;
		CStringCache &mp_StringCache;
		CBuildSystemPreprocessorValues const &mp_Values;
		NContainer::TCVector<CBuildSystemPreprocessorDecision> *mp_pDecisions = nullptr;
		NStr::CStr mp_FileLocation;
	};
}
