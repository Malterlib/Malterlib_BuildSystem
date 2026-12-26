// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_BuildSystem_DataForwardDeclare.h"
#include "Malterlib_BuildSystem_Group.h"
#include "Malterlib_BuildSystem_FilePosition.h"
#include "Malterlib_BuildSystem_Data.h"

namespace NMib::NBuildSystem
{
	struct CWorkspaceInfo;

	struct CTargetDependencyInfo
	{
		DMibReturnsPart() NStr::CStr const &f_GetName() const;

		DMibListLinkDS_Link(CTargetDependencyInfo, m_Link);
		CEntityMutablePointer m_pEntity;
		NContainer::TCVector<CEntityMutablePointer> m_ReplacedEntities; // Other declarations retained for target property lookup.
		NContainer::TCMap<CEntity const *, bool> m_MergedPassedOn;      // Passed-on declarations already merged. The value records whether each was indirect.
		CFilePosition m_Position;
		bool m_bLink = false;
		bool m_bExternal = false;
		bool m_bIndirect = false;
		bool m_bIndirectOrdered = false;
		bool m_bObjectLibrary = false;
		bool m_bOrdered = true;                                         // An unordered dependency still exposes its target's properties.
		bool m_bPassesOn = false;                                       // False for unlinked None dependencies, even if they order generated files.
		NStr::CStr m_MergedStage;                                       // Merged values exposed to generators as Dependency.*Evaluated.
		bool m_bMergedLink = false;
		bool m_bMergedCompileAfterGenerated = false;
	};

	struct CTargetFileInfo : public CGroupMember
	{
		DMibReturnsPart() NStr::CStr const &f_GetName() const;
		NStr::CStr f_GetGroupPath() const;

		NStorage::TCPointer<CGroupInfo> m_pGroup;
		CEntityMutablePointer m_pEntity;
	};

	struct CFileKey
	{
		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;

		auto operator <=> (CFileKey const &_Other) const noexcept = default;

		NStr::CStr m_FileName;
		NStr::CStr m_GroupPath;
	};

	struct align_cacheline CTargetInfo : public CGroupMember
	{
		struct CCompareByName
		{
			COrdering_Strong operator () (CTargetInfo const *_pLeft, CTargetInfo const *_pRight) const;
		};

		CTargetInfo(CWorkspaceInfo *_pSolution);
		CTargetInfo();
		~CTargetInfo();

		DMibReturnsPart() NStr::CStr const &f_GetName() const;
		NStr::CStr f_GetPath() const;

		NContainer::TCMap<NStr::CStr, CGroupInfo> m_Groups;
		CGroupInfo m_RootGroup;
		NStr::CStr m_EntityName;
		NStorage::TCPointer<CWorkspaceInfo> m_pWorkspace;
		NStorage::TCPointer<CGroupInfo> m_pGroup;

		CEntityMutablePointer m_pOuterEntity;
		CEntityMutablePointer m_pInnerEntity;

		NContainer::TCMap<NStr::CStr, CTargetDependencyInfo> m_DependenciesMap;
		DMibListLinkDS_List(CTargetDependencyInfo, m_Link) m_DependenciesOrdered;
		NContainer::TCSet<NStr::CStr> m_TriedDependenciesMap;

		NContainer::TCMap<CFileKey, CTargetFileInfo> m_Files;

		CDependenciesBackup m_DependenciesBackup;

		NContainer::TCSet<NStr::CStr> m_AlreadyAddedGroups;
		NEncoding::CEJsonSorted m_MergedDependencies;                                    // Merged dependency values from the previous evaluation.
		NContainer::TCVector<NContainer::TCVector<CEntityKey>> m_CopiedDependencyGroups; // Key paths from the inner target entity, including distinguisher groups.

		bool m_bIsExpanded = false;
		bool m_bObjectLibrary = false;
	};
}

#include "Malterlib_BuildSystem_Target.hpp"
