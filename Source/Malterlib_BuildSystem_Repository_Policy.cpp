// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_BuildSystem_Repository.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Git/Helpers/Credentials>
#include <Mib/Git/HostingProvider>
#include <Mib/Git/Policy>

namespace NMib::NBuildSystem::NRepository
{
	struct CApplyPolicyOptions
	{
		CStr f_PretendDescription() const;

		CStr m_Repository;
		CStr m_Url;
		NConcurrency::TCActor<CGitHostingProvider> m_HostingProvider;
		TCFunction<void (EOutputType _OutputType, CStr const &_String)> m_fOutputInfo;
		EApplyPolicyFlag m_Flags = EApplyPolicyFlag::mc_None;
	};

	CStr CApplyPolicyOptions::f_PretendDescription() const
	{
		if (fg_IsSet(m_Flags, EApplyPolicyFlag::mc_Pretend))
			return "Would have: ";
		else
			return "";
	}

	TCFuture<bool> fg_ApplyPolicies_RepositorySettings(CApplyPolicyOptions _Options, CEJsonSorted _Policy)
	{
		TCActor<CGitPolicyActor> PolicyActor = fg_Construct();
		auto DestroyPolicyActor = co_await fg_AsyncDestroy(PolicyActor);

		CGitPolicyActor::CApplyPolicyContext Context
			{
				.m_Repository = _Options.m_Repository
				, .m_HostingProvider = _Options.m_HostingProvider
				, .m_fOnCreate = g_ActorFunctor / [=](CStr _Name, CStr _CreatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo(EOutputType_Warning, "{}Applying policy resulted in created repository '{}'"_f << _Options.f_PretendDescription() << _Options.m_Url);

					co_return {};
				}
				, .m_fOnUpdate = g_ActorFunctor / [=](CStr _Name, CStr _UpdatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in updated repository properties on repository '{}'. Updated values:\n{}"_f
							<< _Options.f_PretendDescription()
							<< _Options.m_Url
							<< _UpdatedValues.f_Indent("    ", true)
						)
					;

					co_return {};
				}
				, .m_bPretend = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_Pretend)
				, .m_bCreateMissing = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_CreateMissing)
			}
		;

		co_return co_await PolicyActor(&CGitPolicyActor::f_ApplyPolicy_Repository, fg_Move(Context), fg_Move(_Policy));
	}

	TCFuture<void> fg_ApplyPolicies_Permissions(CApplyPolicyOptions _Options, CEJsonSorted _Policy)
	{
		co_await ECoroutineFlag_CaptureExceptions;

		TCActor<CGitPolicyActor> PolicyActor = fg_Construct();
		auto DestroyPolicyActor = co_await fg_AsyncDestroy(PolicyActor);

		CGitPolicyActor::CApplyPolicyContext Context
			{
				.m_Repository = _Options.m_Repository
				, .m_HostingProvider = _Options.m_HostingProvider
				, .m_fOnCreate = g_ActorFunctor / [=](CStr _Name, CStr _CreatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Normal
							, "{}Applying policy resulted in add permissions to repository '{}': {}"_f << _Options.f_PretendDescription() << _Options.m_Url << _CreatedValues
						)
					;

					co_return {};
				}
				, .m_fOnUpdate = g_ActorFunctor / [=](CStr _Name, CStr _UpdatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in updated permissions on repository '{}': {}"_f << _Options.f_PretendDescription() << _Options.m_Url << _UpdatedValues
						)
					;

					co_return {};
				}
				, .m_fOnDelete = g_ActorFunctor / [=](CStr _Name, CStr _DeletedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in removed permissions on repository '{}': {}"_f << _Options.f_PretendDescription() << _Options.m_Url << _DeletedValues
						)
					;

					co_return {};
				}
				, .m_bPretend = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_Pretend)
			}
		;

		co_await PolicyActor(&CGitPolicyActor::f_ApplyPolicy_Permissions, fg_Move(Context), fg_Move(_Policy));

		co_return {};
	}

	CGitPolicyActor::CApplyPolicyContext fg_BranchProtectionContext(CApplyPolicyOptions const &_Options)
	{
		return CGitPolicyActor::CApplyPolicyContext
			{
				.m_Repository = _Options.m_Repository
				, .m_HostingProvider = _Options.m_HostingProvider
				, .m_fOnCreate = g_ActorFunctor / [=](CStr _Name, CStr _CreatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Normal
							, "{}Applying policy resulted in created branch protection rule for branch pattern '{}' on '{}'"_f << _Options.f_PretendDescription() << _Name << _Options.m_Url
						)
					;

					co_return {};
				}
				, .m_fOnUpdate = g_ActorFunctor / [=](CStr _Name, CStr _UpdatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in updated branch protection rule for branch pattern '{}' on '{}'. Updated values:\n{}"_f
							<< _Options.f_PretendDescription()
							<< _Name
							<< _Options.m_Url
							<< _UpdatedValues.f_Indent("    ", true)
						)
					;

					co_return {};
				}
				, .m_fOnDelete = g_ActorFunctor / [=](CStr _Name, CStr _DeletedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in deleted branch protection rule for branch pattern '{}' on '{}'"_f << _Options.f_PretendDescription() << _Name << _Options.m_Url
						)
					;

					co_return {};
				}
				, .m_bPretend = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_Pretend)
			}
		;
	}

	CGitPolicyActor::CApplyPolicyContext fg_GenericRulesContext(CApplyPolicyOptions const &_Options)
	{
		return CGitPolicyActor::CApplyPolicyContext
			{
				.m_Repository = _Options.m_Repository
				, .m_HostingProvider = _Options.m_HostingProvider
				, .m_fOnCreate = g_ActorFunctor / [=](CStr _Name, CStr _CreatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Normal
							, "{}Applying policy resulted in created generic ruleset for branch pattern '{}' on '{}'"_f << _Options.f_PretendDescription() << _Name << _Options.m_Url
						)
					;

					co_return {};
				}
				, .m_fOnUpdate = g_ActorFunctor / [=](CStr _Name, CStr _UpdatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in updated generic ruleset for branch pattern '{}' on '{}'. Updated values:\n{}"_f
							<< _Options.f_PretendDescription()
							<< _Name
							<< _Options.m_Url
							<< _UpdatedValues.f_Indent("    ", true)
						)
					;

					co_return {};
				}
				, .m_fOnDelete = g_ActorFunctor / [=](CStr _Name, CStr _DeletedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in deleted generic ruleset '{}' on '{}'"_f << _Options.f_PretendDescription() << _Name << _Options.m_Url
						)
					;

					co_return {};
				}
				, .m_fOnUnmanageable = g_ActorFunctor / [=](CStr _Name, CStr _Reasons) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "Applying policy skipped generic ruleset '{}' on '{}', since updating it would lose what the policy can't express:\n{}"_f
							<< _Name
							<< _Options.m_Url
							<< _Reasons.f_Indent("    ", true)
						)
					;

					co_return {};
				}
				, .m_bPretend = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_Pretend)
			}
		;
	}

	TCFuture<void> fg_ApplyPolicies_Rules(CApplyPolicyOptions _Options, CEJsonSorted _Policy)
	{
		TCActor<CGitPolicyActor> PolicyActor = fg_Construct();
		auto DestroyPolicyActor = co_await fg_AsyncDestroy(PolicyActor);

		co_await PolicyActor(&CGitPolicyActor::f_ApplyPolicy_Rules, fg_BranchProtectionContext(_Options), fg_GenericRulesContext(_Options), fg_Move(_Policy));

		co_return {};
	}

	TCFuture<void> fg_ApplyPolicies_ActionsSettings(CApplyPolicyOptions _Options, CEJsonSorted _Policy)
	{
		TCActor<CGitPolicyActor> PolicyActor = fg_Construct();
		auto DestroyPolicyActor = co_await fg_AsyncDestroy(PolicyActor);

		CGitPolicyActor::CApplyPolicyContext Context
			{
				.m_Repository = _Options.m_Repository
				, .m_HostingProvider = _Options.m_HostingProvider
				, .m_fOnUpdate = g_ActorFunctor / [=](CStr _Name, CStr _UpdatedValues) -> TCFuture<void>
				{
					_Options.m_fOutputInfo
						(
							EOutputType_Warning
							, "{}Applying policy resulted in updated actions settings on repository '{}'. Updated values:\n{}"_f
							<< _Options.f_PretendDescription()
							<< _Options.m_Url
							<< _UpdatedValues.f_Indent("    ", true)
						)
					;

					co_return {};
				}
				, .m_bPretend = fg_IsSet(_Options.m_Flags, EApplyPolicyFlag::mc_Pretend)
			}
		;

		co_await PolicyActor(&CGitPolicyActor::f_ApplyPolicy_ActionsSettings, fg_Move(Context), fg_Move(_Policy));

		co_return {};
	}

	/// Stops before the next section of the policy once _pCancelled is set
	auto fg_ApplyPolicies
		(
			CStr _Url
			, CStr _RepoDir
			, CEJsonSorted _Policy
			, EApplyPolicyFlag _Flags
			, TCFunction<void (EOutputType _OutputType, CStr const &_String)> _fOutputInfo
			, TCSharedPointer<TCAtomic<bool>> _pCancelled
		)
		-> TCFuture<void>
	{
		co_await ECoroutineFlag_CaptureExceptions;

		auto fCheckCancelled = [&]() -> TCWrapped<void>
			{
				if (_pCancelled && _pCancelled->f_Load())
					return DMibErrorInstance("Aborted");

				return {};
			}
		;

		NWeb::NHTTP::CURL Url(_Url);
		CStr Provider = fg_GetHostingProviderClassName(_Url);
		if (Provider.f_IsEmpty())
			co_return DMibErrorInstance("Unsupported hosting provider for '{}'"_f << Url.f_GetHost());

		CStr HostingProviderToken = co_await fg_GetGitCredentials(Url, _RepoDir);

		auto HostingProvider = CGitHostingProvider::fs_CreateHostingProvider(Provider);
		auto DestroyHostingProvider = co_await fg_AsyncDestroy(HostingProvider);

		if (HostingProviderToken)
			co_await HostingProvider(&CGitHostingProvider::f_Login, CEJsonSorted{"Token"_= HostingProviderToken});

		CApplyPolicyOptions Options
			{
				.m_Repository = CStr::fs_Join(Url.f_GetPath(), "/").f_RemoveSuffix(".git")
				, .m_Url = _Url
				, .m_HostingProvider = HostingProvider
				, .m_fOutputInfo = _fOutputInfo
				, .m_Flags = _Flags
			}
		;

		auto fErrorContext = [&](CStr const &_Section) -> CStr
			{
				return "Error applying {} policy to '{}'"_f << _Section << _Url;
			}
		;

		auto pRepositorySettings = _Policy.f_GetMember("RepositorySettings");
		if (pRepositorySettings || fg_IsSet(_Flags, EApplyPolicyFlag::mc_CreateMissing))
		{
			// When --apply-policy-create-missing is set without a RepositorySettings block,
			// pass empty settings so the create-on-404 path still fires. On the update path
			// this becomes a no-op (nothing to diff). Safe defaults for visibility are
			// applied inside each hosting-provider's f_CreateRepository (e.g. GitHub defaults
			// to private on create when the caller didn't specify) so we don't need to
			// synthesize them here, which would incorrectly be seen as a wanted update on
			// existing repositories.
			CEJsonSorted const EmptySettings(EJsonType_Object);
			auto const &Settings = pRepositorySettings ? *pRepositorySettings : EmptySettings;

			co_await fCheckCancelled();
			bool bCreated = co_await (fg_ApplyPolicies_RepositorySettings(Options, Settings) % fErrorContext("RepositorySettings"));
			if (bCreated && fg_IsSet(_Flags, EApplyPolicyFlag::mc_Pretend))
				co_return {};
		}

		if (auto pPermissions = _Policy.f_GetMember("Permissions"))
		{
			co_await fCheckCancelled();
			co_await (fg_ApplyPolicies_Permissions(Options, *pPermissions) % fErrorContext("Permissions"));
		}

		if (_Policy.f_GetMember("BranchProtection") || _Policy.f_GetMember("GenericRules") || _Policy.f_GetMember("RemoveOther"))
		{
			co_await fCheckCancelled();
			co_await (fg_ApplyPolicies_Rules(Options, _Policy) % fErrorContext("BranchProtection and GenericRules"));
		}

		if (auto pActions = _Policy.f_GetMember("ActionsSettings"))
		{
			co_await fCheckCancelled();
			co_await (fg_ApplyPolicies_ActionsSettings(Options, *pActions) % fErrorContext("ActionsSettings"));
		}

		co_return {};
	}
}
