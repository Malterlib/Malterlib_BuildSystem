// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem.h"
#include <Mib/Encoding/EJson>

namespace NMib::NBuildSystem
{
	TCUnsafeFuture<CBuildSystem::ERetry> DMibWorkaroundUBSanSectionErrors CBuildSystem::fs_RunBuildSystem
		(
			NFunction::TCFunctionMovable<TCFuture<CBuildSystem::ERetry> (CBuildSystem *_pBuildSystem)> _fCommand
			, NStorage::TCSharedPointer<CCommandLineControl> const &_pCommandLine
			, NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> const &_fOutputConsole
			, CGenerateOptions const &_GenerateOptions
		)
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		TCSharedPointer<TCAtomic<bool>> pCancelled = fg_Construct();

		auto CancellationSubscription = _pCommandLine->f_RegisterForCancellation
			(
				g_ActorFunctor
				(
					g_ActorSubscription / []()
					{
					}
				)
				/ [pCancelled, _pCommandLine, nAborts = 0]() mutable -> TCFuture<bool>
				{
					if (nAborts > 5)
						co_await _pCommandLine->f_StdErr("\33[2K\rAborting again won't make it go faster\n");
					else if (nAborts > 0)
						co_await _pCommandLine->f_StdErr("\33[2K\rAlready aborting\n");
					else
						co_await _pCommandLine->f_StdErr("\33[2K\rAborting\n");

					++nAborts;
					pCancelled->f_Exchange(true);
					co_return false;
				}
			)
		;

		co_await fg_ContinueRunningOnActor(fg_ConcurrentActorLowPrio());

		CBuildSystem::ERetry Retry = CBuildSystem::ERetry_Again;
		while (Retry != CBuildSystem::ERetry_None)
		{
			auto AnsiFlags = _pCommandLine->f_AnsiEncoding().f_Flags();
			CBuildSystem BuildSystem(AnsiFlags, _pCommandLine->m_CommandLineWidth, _fOutputConsole, pCancelled, _GenerateOptions.m_bShowProgress);

			if (_GenerateOptions.m_DetailedPositions == EDetailedPositions_Enable)
				BuildSystem.f_SetEnablePositions();

			if (_GenerateOptions.m_bDetailedValues)
				BuildSystem.f_SetEnableValues();

			if (Retry == CBuildSystem::ERetry_Again_NoReconcileOptions)
				BuildSystem.f_NoReconcileOptions();
			else if (Retry == CBuildSystem::ERetry_Again_ForceUpdate)
				BuildSystem.f_ForceUpdate();
			else if (Retry == CBuildSystem::ERetry_Again_EnablePositions)
				BuildSystem.f_SetEnablePositions();

			auto RetryResult = co_await _fCommand(&BuildSystem).f_Wrap();
			if (!RetryResult)
			{
				if
				(
					!BuildSystem.f_GetDisableOnDemandPositions()
					&& RetryResult.f_HasExceptionType<NStr::CExceptionParse>()
					&& !BuildSystem.f_EnablePositions()
					&& _GenerateOptions.m_DetailedPositions == EDetailedPositions_OnDemand
				)
				{
					CAnsiEncoding AnsiEncoding(AnsiFlags);

					_fOutputConsole
						(
							"\n"
							"{}Provisional errors:{}\n"
							"{}\n"_f
							<< AnsiEncoding.f_StatusError()
							<< AnsiEncoding.f_Default()
							<< RetryResult.f_GetExceptionStr()
							, true
						)
					;
					_fOutputConsole
						(
							"\n"
							"{}Re-running with detailed positions.{} See: --detailed-positions. {}\n"
							"\n"_f
							<< AnsiEncoding.f_StatusWarning()
							<< AnsiEncoding.f_Default()
							<< (BuildSystem.f_EnableValues() ? "" : "Detailed values is not enabled. See --detailed-values")
							, true
						)
					;

					Retry = CBuildSystem::ERetry_Again_EnablePositions;
				}
				else
					co_return RetryResult.f_GetException();
			}
			else
				Retry = *RetryResult;

			if (Retry == CBuildSystem::ERetry_Relaunch || Retry == CBuildSystem::ERetry_Relaunch_NoReconcileOptions)
				co_return Retry;
		}
		co_return CBuildSystem::ERetry_None;
	}

	bool CBuildSystem::CRepoFilter::f_IsEmpty() const
	{
		return f_MatchesAllNames() && m_Type.f_IsEmpty() && m_Branch.f_IsEmpty() && m_Tags.f_IsEmpty() && !m_bOnlyChanged && !m_bFormat && !m_bTidy;
	}

	bool CBuildSystem::CRepoFilter::f_MatchesAllNames() const
	{
		return m_NameWildcards.f_Contains("*") >= 0;
	}

	// An empty list of wildcards, as a script passes when it selected nothing, selects no repository, so a command has nothing to do
	bool CBuildSystem::CRepoFilter::f_MatchesNoNames() const
	{
		return m_NameWildcards.f_IsEmpty();
	}

	// A Git root that the build system doesn't define, which list-repos lists, has no type, tags, branch or settings to match, so it is
	// selected only by a name filter that matches '.' and no other filter. A Perforce root has an entry of its own, of type Root.
	bool CBuildSystem::CRepoFilter::f_MatchesRootWithoutDefinition() const
	{
		CRepoFilter WithoutName = *this;
		WithoutName.m_NameWildcards = {"*"};
		if (!WithoutName.f_IsEmpty())
			return false;

		return f_MatchesName(".");
	}

	// _Name is the repository's path relative to the base directory, and "." for the base directory itself.
	bool CBuildSystem::CRepoFilter::f_MatchesName(NStr::CStr const &_Name) const
	{
		if (f_MatchesAllNames())
			return true;

		return NStr::fg_StrMatchesAnyWildcardInContainer<NStr::EMatchWildcardResult_WholeStringMatchedAndPatternExhausted>(_Name, m_NameWildcards);
	}

	CBuildSystem::CRepoFilter CBuildSystem::CRepoFilter::fs_ParseParams(NEncoding::CEJsonSorted const &_Params)
	{
		CBuildSystem::CRepoFilter Filter;

		// The option is a list of wildcards, which the command line reads from a JSON array or from wildcards separated by commas. An empty
		// list, as a script passes when it selected nothing, matches no repository.
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoName))
			Filter.m_NameWildcards = pValue->f_StringArray();
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoType))
			Filter.m_Type = pValue->f_String();
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoBranch))
			Filter.m_Branch = pValue->f_String();
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoTags))
			Filter.m_Tags.f_AddContainer(pValue->f_String().f_Split<true>(";"));
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoOnlyChanged))
			Filter.m_bOnlyChanged = pValue->f_Boolean();
		if (auto pValue = _Params.f_GetMember(gc_ConstString_RepoIncludePull))
			Filter.m_bIncludePull = pValue->f_Boolean();

		return Filter;
	}

	TCUnsafeFuture<CBuildSystem::ERetry> CBuildSystem::f_Action_Repository_Update(CGenerateOptions const &_GenerateOptions)
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		CGenerateEphemeralState GenerateState;
		if (ERetry Retry = co_await fp_GeneratePrepare(_GenerateOptions, GenerateState, nullptr); Retry != ERetry_None)
			co_return Retry;
		co_return ERetry_None;
	}
}
