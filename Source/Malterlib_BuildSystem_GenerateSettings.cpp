// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem_GenerateSettings.h"
#include <Mib/Encoding/EJson>
#include <Mib/File/File>

namespace NMib::NBuildSystem
{
	bool CGenerateSettings::operator == (CGenerateSettings const &_Right) const noexcept
	{
		if (m_SourceFile != _Right.m_SourceFile)
			return false;
		if (m_BaseDirectory != _Right.m_BaseDirectory)
			return false;
		if (m_OutputDir != _Right.m_OutputDir)
			return false;
		if (m_Generator != _Right.m_Generator)
			return false;
		if (m_Workspace != _Right.m_Workspace)
			return false;
		if (m_Action != _Right.m_Action)
			return false;
		if (m_GenerationFlags != _Right.m_GenerationFlags)
			return false;
		return true;
	}

	// Build files use this directory as Builtin.BasePathAbsolute to locate sources. The default output directory is relative to it.
	NStr::CStr CGenerateSettings::f_BaseDirectory() const
	{
		if (!m_BaseDirectory.f_IsEmpty())
			return NFile::CFile::fs_GetExpandedPath(m_BaseDirectory);

		return NFile::CFile::fs_GetPath(NFile::CFile::fs_GetExpandedPath(m_SourceFile));
	}

	void CGenerateOptions::f_ParseReconcileActions(NEncoding::CEJsonSorted const &_Params)
	{
		m_bReconcileForce = _Params[gc_ConstString_ReconcileForce].f_Boolean();

		if (auto *pValue = _Params.f_GetMember("VerifyHook"))
		{
			m_VerifyHook = pValue->f_String();
			if (m_VerifyHook.f_IsEmpty())
				DMibError("--verify-hook requires a nonempty command");

			m_pVerifyHookBatch = fg_Construct();
		}
		m_bReconcileNoOptions = _Params[gc_ConstString_ReconcileNoOptions].f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_ApplyRepoPolicy))
			m_bApplyRepoPolicy = pValue->f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_ApplyRepoPolicyPretend))
			m_bApplyRepoPolicyPretend = pValue->f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_ApplyRepoPolicyCreateMissing))
			m_bApplyRepoPolicyCreateMissing = pValue->f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_UpdateLfsReleaseIndexes))
			m_bUpdateLfsReleaseIndexes = pValue->f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_UpdateLfsReleaseIndexesPretend))
			m_bUpdateLfsReleaseIndexesPretend = pValue->f_Boolean();

		if (auto *pValue = _Params.f_GetMember(gc_ConstString_UpdateLfsReleaseIndexesPruneOrphanedAssets))
			m_bUpdateLfsReleaseIndexesPruneOrphanedAssets = pValue->f_Boolean();

		for (auto &RepoOptions : _Params[gc_ConstString_Reconcile].f_String().f_Split<true>(","))
		{
			CStr WildCard;
			CStr ActionStr;
			aint nParsed = 0;
			(CStr::CParse("{}:{}") >> WildCard >> ActionStr).f_Parse(RepoOptions, nParsed);
			if (nParsed != 2)
				DError("Invalid format for --reconcile. Expected --reconcile=Wildcard:Action[,Wildcard:Action]...");
			EHandleRepositoryAction Action;
			if (ActionStr == gc_ConstString_auto.m_String)
				Action = EHandleRepositoryAction_Auto;
			else if (ActionStr == gc_ConstString_reset.m_String)
				Action = EHandleRepositoryAction_Reset;
			else if (ActionStr == gc_ConstString_rebase.m_String)
				Action = EHandleRepositoryAction_Rebase;
			else if (ActionStr == gc_ConstString_leave.m_String)
				Action = EHandleRepositoryAction_Leave;
			else if (ActionStr == gc_ConstString_init.m_String)
				Action = EHandleRepositoryAction_Init;
			else if (ActionStr == gc_ConstString_clone_remote.m_String)
				Action = EHandleRepositoryAction_CloneRemote;
			else if (ActionStr == gc_ConstString_fork_remote.m_String)
				Action = EHandleRepositoryAction_ForkRemote;
			else
				DError("Invalid format for --reconcile. Expected action to be one of: [auto, reset, rebase, leave, init, clone-remote, fork-remote]");

			m_ReconcileActions[WildCard] = Action;
		}

		for (auto &RepoOptions : _Params[gc_ConstString_ReconcileRemoved].f_String().f_Split<true>(","))
		{
			CStr WildCard;
			CStr ActionStr;
			aint nParsed = 0;
			(CStr::CParse("{}:{}") >> WildCard >> ActionStr).f_Parse(RepoOptions, nParsed);
			if (nParsed != 2)
				DError("Invalid format for --reconcile-removed. Expected --reconcile-revomed=Wildcard:Action[,Wildcard:Action]...");
			EHandleRepositoryRemovedAction Action;
			if (ActionStr == gc_ConstString_leave.m_String)
				Action = EHandleRepositoryRemovedAction_Leave;
			else if (ActionStr == gc_ConstString_delete.m_String)
				Action = EHandleRepositoryRemovedAction_Delete;
			else
				DError("Invalid format for --reconcile-removed. Expected action to be one of: [leave, delete]");

			m_ReconcileRemovedActions[WildCard] = Action;
		}

		if (auto *pValue = _Params.f_GetMember("ReconcileCheckout"))
		{
			for (auto &RepoOptions : pValue->f_String().f_Split<true>(","))
			{
				CStr WildCard;
				CStr ActionStr;
				aint nParsed = 0;
				(CStr::CParse("{}:{}") >> WildCard >> ActionStr).f_Parse(RepoOptions, nParsed);
				if (nParsed != 2)
					DError("Use --reconcile-checkout=<Wildcard>:switch. Separate multiple entries with commas.");
				if (ActionStr != "switch")
					DError("The only action for --reconcile-checkout is 'switch'.");

				m_ReconcileCheckoutActions[WildCard] = EHandleRepositoryCheckoutAction_Switch;
			}
		}
	}
}
