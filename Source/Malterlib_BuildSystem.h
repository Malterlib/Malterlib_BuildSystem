// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#ifdef __cplusplus

#include "Malterlib_BuildSystem_Find.h"
#include "Malterlib_BuildSystem_Data.h"
#include <Mib/Concurrency/ThreadSafeQueue>
#include <Mib/Concurrency/AsyncResult>
#include <Mib/Concurrency/ParallellForEach>
#include <Mib/Concurrency/DistributedApp>
#include <Mib/CommandLine/AnsiEncoding>
#include <Mib/Perforce/Ignore>

namespace NMib::NBuildSystem
{
	struct CBuildSystem;
	struct CWorkspaceInfo;
	struct CTargetInfo;
}

#include "Malterlib_BuildSystem_Generator.h"
#include "Malterlib_BuildSystem_Group.h"
#include "Malterlib_BuildSystem_Target.h"
#include "Malterlib_BuildSystem_Workspace.h"
#include "Malterlib_BuildSystem_ConfigurationData.h"
#include "Malterlib_BuildSystem_Error.h"
#include "Malterlib_BuildSystem_GenerateSettings.h"
#include "Malterlib_BuildSystem_GeneratorState.h"
#include "Malterlib_BuildSystem_Syntax.h"
#include "Malterlib_BuildSystem_ParallelForEach.h"
#include "Malterlib_BuildSystem_ValuePotentiallyByRef.h"
#include "Malterlib_BuildSystem_Preprocessor.h"
#include "Malterlib_BuildSystem_RepositorySignatures.h"
#include "Malterlib_BuildSystem_SignaturePolicy.h"

namespace NMib::NBuildSystem
{
	struct CBuildSystemPropertyInfo
	{
		CFilePosition const &f_FallbackPosition() const;
		CBuildSystemUniquePositions f_GetPositions() const;

		CProperty const *m_pProperty = nullptr;
		NStorage::TCSharedPointer<CBuildSystemUniquePositions> m_pPositions;
		CFilePosition const *m_pFallbackPosition = nullptr;
	};

	// The member functions run to completion: the build system runs on concurrent actors, and each command joins what it starts
	struct DMibRunsToCompletion CBuildSystem : public NConcurrency::CAllowUnsafeThis
	{
		struct CSignatureVerifier
		{
			NStr::CStr m_File;
			NTime::CTime m_BuildTime;
		};

		using FOutputConsole = NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)>;

		enum ERetry
		{
			ERetry_None
			, ERetry_Again
			, ERetry_Again_ForceUpdate
			, ERetry_Again_NoReconcileOptions
			, ERetry_Again_EnablePositions
			, ERetry_Relaunch
			, ERetry_Relaunch_NoReconcileOptions
		};

		struct CReleasePackageOptions
		{
			bool m_bPretend = false;                        // Build without publishing. Verify packages with a Bootstrap setting.
			bool m_bPrepare = false;                        // Write the bootstrap file list instead of building the archive
			NContainer::TCVector<NStr::CStr> m_SignCommand; // MalterlibCloud path and arguments, or empty to leave the list unsigned
		};

		struct CRepoFilter
		{
			static CRepoFilter fs_ParseParams(NEncoding::CEJsonSorted const &_Params);

			bool f_IsEmpty() const;
			bool f_MatchesAllNames() const;
			bool f_MatchesNoNames() const;
			bool f_MatchesRootWithoutDefinition() const;
			bool f_MatchesName(NStr::CStr const &_Name) const;

			NContainer::TCVector<NStr::CStr> m_NameWildcards = {"*"}; // Any matching wildcard selects the repository. An empty list selects none.
			NStr::CStr m_Type;
			NStr::CStr m_Branch;
			NContainer::TCSet<NStr::CStr> m_Tags;
			bool m_bOnlyChanged = false;
			bool m_bIncludePull = false;
			bool m_bFormat = false;                                   // Only repositories with Repository.Format.
			bool m_bTidy = false;                                     // Only repositories with Repository.Tidy.Enabled.
			bool m_bIncludePerforceRoot = false;                      // The Perforce root's entry; branch and only-changed filters leave it out
		};

		struct CWindowsSetupOptions
		{
			bool m_bAcceptLicenses = false;
			bool m_bPretend = false;
		};

		// The files of a repository that 'mib tidy' and the checks plugin check: wildcards matched against the paths
		// relative to the repository, from Repository.Tidy.
		struct CRepoTidyFiles
		{
			NContainer::TCVector<NStr::CStr> m_IncludeFiles; // The files checked, or all when empty.
			NContainer::TCVector<NStr::CStr> m_ExcludeFiles; // The files not checked.
		};

		enum ERepoCleanupBranchesFlag
		{
			ERepoCleanupBranchesFlag_None            = 0
			, ERepoCleanupBranchesFlag_Pretend       = DMibBit(0)
			, ERepoCleanupBranchesFlag_AllRemotes    = DMibBit(1)
			, ERepoCleanupBranchesFlag_UpdateRemotes = DMibBit(2)
			, ERepoCleanupBranchesFlag_Verbose       = DMibBit(3)
			, ERepoCleanupBranchesFlag_Force         = DMibBit(4)
		};

		enum ERepoCleanupTagsFlag
		{
			ERepoCleanupTagsFlag_None            = 0
			, ERepoCleanupTagsFlag_Pretend       = DMibBit(0)
			, ERepoCleanupTagsFlag_AllRemotes    = DMibBit(1)
			, ERepoCleanupTagsFlag_UpdateRemotes = DMibBit(2)
			, ERepoCleanupTagsFlag_Verbose       = DMibBit(3)
			, ERepoCleanupTagsFlag_Force         = DMibBit(4)
		};

		enum ERepoStatusFlag
		{
			ERepoStatusFlag_None                       = 0
			, ERepoStatusFlag_Verbose                  = DMibBit(0)
			, ERepoStatusFlag_UpdateRemotes            = DMibBit(1)
			, ERepoStatusFlag_OnlyTracked              = DMibBit(2)
			, ERepoStatusFlag_ShowUnchanged            = DMibBit(3)
			, ERepoStatusFlag_AllBranches              = DMibBit(4)
			, ERepoStatusFlag_UseDefaultUpstreamBranch = DMibBit(5)
			, ERepoStatusFlag_OpenEditor               = DMibBit(6)
			, ERepoStatusFlag_NonDefaultToAll          = DMibBit(7)
			, ERepoStatusFlag_NeedActionOnPush         = DMibBit(8)
			, ERepoStatusFlag_NeedActionOnPull         = DMibBit(9)
			, ERepoStatusFlag_NeedActionOnLocalChanges = DMibBit(10)
			, ERepoStatusFlag_NeedActionOnPushDefault  = DMibBit(11)
		};

		enum ERepoListCommitsFlag
		{
			ERepoListCommitsFlag_None            = 0
			, ERepoListCommitsFlag_UpdateRemotes = DMibBit(0)
			, ERepoListCommitsFlag_Compact       = DMibBit(1)
			, ERepoListCommitsFlag_Changelog     = DMibBit(2)
		};

		enum ERepoPushFlag
		{
			ERepoPushFlag_None              = 0
			, ERepoPushFlag_Pretend         = DMibBit(0)
			, ERepoPushFlag_FollowTags      = DMibBit(1)
			, ERepoPushFlag_NonDefaultToAll = DMibBit(2)
			, ERepoPushFlag_Force           = DMibBit(3)
			, ERepoPushFlag_PushPulls       = DMibBit(4)
			, ERepoPushFlag_Json            = DMibBit(5)
		};

		enum ERepoCommitFlag
		{
			ERepoCommitFlag_None     = 0
			, ERepoCommitFlag_SkipCi = DMibBit(0)
		};

		enum ERepoBranchFlag
		{
			ERepoBranchFlag_None      = 0
			, ERepoBranchFlag_Pretend = DMibBit(0)
			, ERepoBranchFlag_Force   = DMibBit(1)
		};

		struct CWildcardColumn
		{
			NStr::CStr m_Name;
			NStr::CStr m_Wildcard;
		};

		struct CExplodeStackEntry
		{
			NEncoding::CEJsonSorted const *m_pExplodedValue;
			NEncoding::CEJsonSorted m_Key;
			NEncoding::CEJsonSorted m_Value;
		};

		struct CEvaluationContext
		{
			inline_always CEvaluationContext(CEvaluatedProperties *_pEvaluatedProperties);

			NContainer::TCMap<CPropertyKey, NContainer::TCSet<CEntity const *>> m_EvalStack;
			CEvaluatedProperties *m_pEvaluatedProperties = nullptr;
			NContainer::TCLinkedList<CExplodeStackEntry> m_ExplodeListStack;
			CBuildSystemSyntax::CFunctionType const *m_pCallingFunction = nullptr;
			NContainer::TCMap<CPropertyKey, CTypeWithPosition> m_OverriddenTypes;
			bool m_bFailUndefinedTypeCheck = true;
		};

		struct CEvalPropertyValueContext
		{
			CEntity &m_Context;
			CEntity &m_OriginalContext;
			CFilePosition const &m_Position;
			CEvaluationContext &m_EvalContext;
			CEvalPropertyValueContext const *m_pParentContext;
			CBuildSystemUniquePositions *m_pStorePositions = nullptr;
		};

		using FEvalPropertyFunction = NFunction::TCFunction
			<
				NEncoding::CEJsonSorted (CBuildSystem const &_This, CEvalPropertyValueContext &_Context, NContainer::TCVector<NEncoding::CEJsonSorted> &&_Params)
			>
		;

		struct CBuiltinFunction;

		using FEvalPropertyFunctionLazy = NFunction::TCFunction
			<
				NEncoding::CEJsonSorted
				(
					CBuildSystem const &_This
					, CEvalPropertyValueContext &_Context
					, CBuildSystemSyntax::CFunctionCall const &_FunctionCall
					, CBuiltinFunction const &_Function
				)
			>
		;

		struct CBuiltinFunction
		{
			CBuiltinFunction() = default;
			CBuiltinFunction(CBuildSystemSyntax::CFunctionType const &_Type, FEvalPropertyFunctionLazy &&_fFunction, CFilePosition &&_Position);

			template <typename tf_FFunction>
			CBuiltinFunction(CBuildSystemSyntax::CFunctionType const &_Type, tf_FFunction &&_fFunction, CFilePosition &&_Position);

			CBuildSystemSyntax::CFunctionType m_Type;
			NStorage::TCVariant<FEvalPropertyFunction, FEvalPropertyFunctionLazy> m_Function{FEvalPropertyFunction{}};
			CFilePosition m_Position;
		};

		struct CFileWithDigest
		{
			NStr::CStr m_Contents;
			NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256> m_pDigest;
		};

		struct CVisualStudioVersion
		{
			NStr::CStr m_FullVersion;
			NStr::CStr m_RootPath;
		};

		struct CForEachRepoDirOptions
		{
			NContainer::TCVector<NStr::CStr> m_Params;
			NStr::CStr m_Application;
			bool m_bParallel = true;
		};

		struct CGitLaunchOptions
		{
			NStr::CStr m_BaseDir;
			NStr::CStr m_InvocationCommand;
			NCommandLine::EAnsiEncodingFlag m_AnsiFlags = NCommandLine::EAnsiEncodingFlag_None;
			uint32 m_TerminalWidth = 0;
			NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> m_fOutputConsole;
			NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> m_pCancelled;
			bool m_bShowProgress = true;
		};

		enum class ECheckLicenseFlag
		{
			mc_None      = 0
			, mc_Fix     = DMibBit(0)
			, mc_ShowAll = DMibBit(1)
		};

		struct CUserSettingComment
		{
			NStr::CStr m_Section;
			NStr::CStr m_DefaultValue;
			NStr::CStr m_Description;
		};

		CBuildSystem
			(
				NCommandLine::EAnsiEncodingFlag _AnsiFlags
				, uint32 _TerminalWidth
				, NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> const &_fOutputConsole
				, NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> const &_pCancelled
				, bool _bShowProgress = true
			)
		;
		CBuildSystem(CBuildSystem const &_Other) = delete;
		CBuildSystem(CBuildSystem &&_Other) = delete;

		void f_SetGeneratorInterface(ICGeneratorInterface *_pInterface) const;
		auto f_GenerateBuildSystem
			(
				NContainer::TCMap<CConfiguration, NStorage::TCUniquePointer<CConfiguraitonData>> *o_pConfigurations
				, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const *_pValues
			)
			const
			-> NConcurrency::TCFuture<void>
		;
		void f_GenerateBuildSystem_Workspace
			(
				CConfiguration const &_Config
				, CConfiguraitonData const &_ConfigData
				, CWorkspaceInfo *_pWorkspace
				, NContainer::TCSet<NStr::CStr> const &_ReservedGroups
				, NStr::CStr const &_DependencyFilesName
			)
			const
		;

		inline_always CGenerateSettings const &f_GetGenerateSettings() const;
		inline_always CGenerateOptions const &f_GetGenerateOptions() const;
		NStr::CStr const &f_GetBaseDir() const;
		bool f_LoadFailed() const;
		bool f_IsSigningRepositories() const;
		auto f_AddGeneratedFile(NStr::CStr const &_File, NStr::CStr const &_Data, NStr::CStr const &_Workspace, bool &_bWasCreated, EGeneratedFileFlag _Flags = EGeneratedFileFlag_None) const
			-> bool
		;
		void f_GenerateGlobalFiles(CBuildSystemData &_BuildSystemData, bool _bBeforeImports) const;
		void f_PopulateAllRepositories(CBuildSystemData &_BuildSystemData) const;
		void f_GenerateWorkspaceFiles(CBuildSystemData &_BuildSystemData, CEntity &_Target) const;
		bool f_GenerateTargetFiles(CBuildSystemData &_BuildSystemData, CEntity &_Target) const;
		void f_ExpandRepositoryEntities(CBuildSystemData &_BuildSystemData) const;
		void f_ExpandCreateTemplateEntities(CBuildSystemData &_BuildSystemData) const;
		void f_ExpandGlobalEntities(CBuildSystemData &_BuildSystemData) const;
		void f_ExpandDynamicImports(CBuildSystemData &_BuildSystemData) const;
		void f_ExpandGlobalTargetsAndWorkspaces(CBuildSystemData &_BuildSystemData) const;
		void f_ExpandTargetDependenciesBackup(CBuildSystemData &_BuildSystemData, CEntity const &_Target, CDependenciesBackup &o_Backup) const;
		void f_ExpandTargetDependencies(CWorkspaceInfo &_Workspace, CBuildSystemData &_BuildSystemData, CEntity const &_Target, CDependenciesBackup &o_Backup) const;
		bool f_ExpandTargetGroups(CBuildSystemData &_BuildSystemData, CEntity const &_Target) const;
		bool f_ExpandTargetFiles(CBuildSystemData &_BuildSystemData, CEntity const &_Target) const;
		void f_ExpandWorkspaceTargets(CBuildSystemData &_BuildSystemData, CEntity const &_Target) const;
		void f_ExpandWorkspaceEntities(CBuildSystemData &_BuildSystemData, CEntity const &_Target) const;
		void f_PopulateTargetAllFiles(CEntity &o_Target) const;
		static void fs_RemoveExpandedEntities(CEntity &_Target);
		bool f_WriteFile(NContainer::CByteVector const &_FileData, NStr::CStr const &_File, NFile::EFileAttrib _AddAttribs = NFile::EFileAttrib_None) const;
		void f_SetFileChanged(NStr::CStr const &_File) const;
		void f_SetFileWritten(NStr::CStr const &_File) const;
		NContainer::TCMap<NStr::CStr, NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256>> f_GetSourceFiles() const;
		auto f_EvaluateData
			(
				CBuildSystemData &_Destination
				, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues
				, CEntity const *_pStartEntity // = nullptr
				, bool _bCopyTree // = true
			)
			const
			-> CEntity const *
		;
		CEntity const *f_EvaluateDataMain(CBuildSystemData &_Destination, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues) const;
		void f_EvalGlobalWorkspaces(CBuildSystemData &_Destination, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> &_Targets) const;
		auto f_EvaluateTargetsInWorkspace(CBuildSystemData &_Destination, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> const &_Targets, CEntity &_Workspace) const
			-> NContainer::TCMap<CEntity *, NContainer::TCSet<NStr::CStr>>
		;
		void f_EvaluateTarget
			(
				CBuildSystemData &_Destination
				, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> const &_Targets
				, CEntity &_Entity
				, NContainer::TCSet<NStr::CStr> &_AlreadyAddedGroups
			)
			const
		;
		NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> f_GetExternalValues(CEntity const &_Entity) const;
		CValuePotentiallyByRef f_EvaluateEntityProperty(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey) const;
		auto f_EvaluateEntityPropertyObject(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<NEncoding::CEJsonSorted> &&_Default = {}) const
			-> CValuePotentiallyByRef
		;
		NStr::CStr f_EvaluateEntityPropertyString(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<NStr::CStr> &&_Default = {}) const;
		auto f_EvaluateEntityPropertyString
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, NStorage::TCOptional<NStr::CStr> &&_Default = {}
			)
			const
			-> NStr::CStr
		;
		bool f_EvaluateEntityPropertyTryBool(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<bool> const &_Default = {}) const;
		bool f_EvaluateEntityPropertyBool(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<bool> const &_Default = {}) const;
		auto f_EvaluateEntityPropertyBool
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, NStorage::TCOptional<bool> const &_Default = {}
				, CEvaluatedProperties *_pEvaluatedProperties = nullptr
			)
			const
			-> bool
		;
		fp64 f_EvaluateEntityPropertyFloat(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<fp64> const &_Default = {}) const;
		int64 f_EvaluateEntityPropertyInteger(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<int64> const &_Default = {}) const;
		auto f_EvaluateEntityPropertyStringArray(CEntity &_Entity, CPropertyKeyReference const &_PropertyKey, NStorage::TCOptional<NContainer::TCVector<NStr::CStr>> &&_Default = {}) const
			-> NContainer::TCVector<NStr::CStr>
		;
		auto f_EvaluateEntityProperty
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, CEvaluatedProperties *_pEvaluatedProperties = nullptr
			)
			const
			-> CValuePotentiallyByRef
		;
		auto f_EvaluateEntityPropertyNoDefault
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, CEvaluatedProperties *_pEvaluatedProperties = nullptr
			)
			const
			-> CValuePotentiallyByRef
		;
		auto f_EvaluateEntityPropertyUncached
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, NContainer::TCMap<CPropertyKey, CEvaluatedProperty> const *_pInitialProperties = nullptr
				, CEvaluatedProperties *_pEvaluatedProperties = nullptr
			)
			const
			-> NEncoding::CEJsonSorted
		;
		auto f_EvaluateEntityPropertyUncachedString
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, NContainer::TCMap<CPropertyKey, CEvaluatedProperty> const *_pInitialProperties = nullptr
				, NStorage::TCOptional<NStr::CStr> const &_Default = {}
			)
			const
			-> NStr::CStr
		;
		auto f_EvaluateEntityPropertyUncachedStringArray
			(
				CEntity &_Entity
				, CPropertyKeyReference const &_PropertyKey
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, NContainer::TCMap<CPropertyKey, CEvaluatedProperty> const *_pInitialProperties = nullptr
				, NStorage::TCOptional<NContainer::TCVector<NStr::CStr>> const &_Default = {}
			)
			const
			-> NContainer::TCVector<NStr::CStr>
		;
		void f_InitEntityForEvaluation(CEntity &_Entity, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues) const;
		void f_InitEntityForEvaluationNoEnv(CEntity &_Entity, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues, EEvaluatedPropertyType _Type) const;
		NEncoding::CEJsonSorted f_GetExternalProperty(CEntity &_Entity, CPropertyKeyReference const &_Key) const;
		bool f_AddExternalProperty(CEntity &_Entity, CPropertyKeyReference const &_Key, NEncoding::CEJsonSorted &&_Value) const;
		NContainer::TCVector<NContainer::TCVector<CConfigurationTuple>> f_EvaluateConfigurationTuples(NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues) const;
		bool f_EvalCondition(CEntity &_Context, CCondition const &_Condition, bool _bTrace = false, CEvaluatedProperties *_pEvaluatedProperties = nullptr) const;
		[[noreturn]] static void fs_ThrowError(CFilePosition const &_Position, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError(CBuildSystemPropertyInfo const &_PropertyInfo, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError(CBuildSystemUniquePositions const &_Positions, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError(CBuildSystemPropertyInfo const &_PropertyInfo, CFilePosition const &_Position, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError(CBuildSystemPropertyInfo const &_PropertyInfo, CBuildSystemUniquePositions const &_Positions, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError(CFilePosition const &_Position, NStr::CStr const &_Error, NContainer::TCVector<CBuildSystemError> const &_Errors);
		[[noreturn]] static void fs_ThrowError(CBuildSystemUniquePositions const &_Positions, NStr::CStr const &_Error, NContainer::TCVector<CBuildSystemError> const &_Errors);
		[[noreturn]] static void fs_ThrowError(CBuildSystemRegistry const &_Registry, NStr::CStr const &_Error);
		[[noreturn]] static void fs_ThrowError
			(
				CEvalPropertyValueContext &_Context
				, CBuildSystemUniquePositions const &_Positions
				, NStr::CStr const &_Error
				, NContainer::TCVector<CBuildSystemError> const &_Errors = {}
			)
		;
		[[noreturn]] static void fs_ThrowError
			(
				CEvalPropertyValueContext &_Context
				, CFilePosition const &_Position
				, NStr::CStr const &_Error
				, NContainer::TCVector<CBuildSystemError> const &_Errors = {}
			)
		;
		[[noreturn]] static void fs_ThrowError(CEvalPropertyValueContext &_Context, NStr::CStr const &_Error, NContainer::TCVector<CBuildSystemError> const &_Errors = {});

		template <typename tf_CValue>
		static auto fs_FindContainingPath(NContainer::TCMap<NStr::CStr, tf_CValue> const &_Paths, NStr::CStr const &_Path, NStr::CStr &o_OwnerPath) -> decltype(_Paths.f_FindEqual(_Path));

		static NStr::CStr fs_GetNameIdentifierString(CBuildSystemRegistry const &_Registry);
		void f_AddSourceFile(NStr::CStr const &_File, NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256> &&_pDigest) const;
		NStr::CStr f_ReadFile(NStr::CStr const &_File) const;
		CFileWithDigest f_ReadFileWithDigest(NStr::CStr const &_File) const;
		NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256> f_ReadFileDigest(NStr::CStr const &_File) const;
		void f_CheckPropertyTypeValue
			(
				CPropertyKeyReference const &_PropertyKey
				, NEncoding::CEJsonSorted const &_Value
				, NEncoding::EEJsonType _ExpectedType
				, CBuildSystemUniquePositions const &_Positions
				, bool _bOptional
			)
			const
		;

		NStr::CStr f_GetEnvironmentVariable(NStr::CStr const &_Name, NStr::CStr const &_Default = {}, bool *o_pExists = nullptr) const;
		NContainer::TCMap<NStr::CStr, NStr::CStr> f_GetPerforceEnvironment() const;
		NContainer::TCMap<NStr::CStr, NStr::CStr> f_GetGenerationEnvironment() const;
		NPerforce::CPerforceIgnore::CRegistrySettings f_GetPerforceRegistry() const;

		void f_NoReconcileOptions();
		void f_ForceUpdate();

		bool f_SingleThreaded() const;

		DMibRunsToCompletionEntry static NConcurrency::TCUnsafeFuture<ERetry> fs_RunBuildSystem
			(
				NFunction::TCFunctionMovable<NConcurrency::TCFuture<CBuildSystem::ERetry> (CBuildSystem *_pBuildSystem)> _fCommand
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
				, NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> const &_fOutputConsole
				, CGenerateOptions const &_GenerateOptions
			)
		;

		NConcurrency::TCUnsafeFuture<bool> f_Action_Generate(CGenerateOptions const &_GenerateOptions, ERetry &o_Retry);
		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Create(CGenerateOptions const &_GenerateOptions);

		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Repository_Update(CGenerateOptions const &_GenerateOptions);
		auto f_Action_Repository_Status
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, ERepoStatusFlag _Flags
				, NContainer::TCVector<NStr::CStr> const &_HideBranches
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		auto f_Action_Repository_ForEachRepo(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, bool _bParallell, NContainer::TCVector<NStr::CStr> const &_Params)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Repository_ForEachRepoDir(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, CForEachRepoDirOptions const &_Options);
		auto f_Action_Repository_GetLocations
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, NContainer::TCVector<NStr::CStr> &o_Locations
				, NContainer::TCVector<NStr::CStr> *o_pAllLocations = nullptr
				, NContainer::TCMap<NStr::CStr, CRepoTidyFiles> *o_pTidyFiles = nullptr
				, NStr::CStr *o_pPerforceRoot = nullptr
				, CRepoFilter const *_pSelectedFilter = nullptr
				, NContainer::TCVector<NStr::CStr> *o_pSelectedLocations = nullptr
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		auto f_Action_Repository_Branch(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, NStr::CStr const &_Branch, ERepoBranchFlag _Flags)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Repository_Unbranch(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, ERepoBranchFlag _Flags);
		auto f_Action_SetupWindows(CGenerateOptions const &_GenerateOptions, CWindowsSetupOptions const &_Options) -> NConcurrency::TCUnsafeFuture<ERetry>;
		auto f_Action_Repository_List
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, bool _bJson
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		auto f_Action_Repository_Base
			(
				CGenerateOptions const &_GenerateOptions
				, NStr::CStr const &_BaseBranch
				, bool _bClear
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		auto f_Action_Repository_CleanupBranches
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, ERepoCleanupBranchesFlag _Flags
				, NContainer::TCVector<NStr::CStr> const &_Branches
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		auto f_Action_Repository_CleanupTags(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, ERepoCleanupTagsFlag _Flags, NContainer::TCVector<NStr::CStr> const &_Tags)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		auto f_Action_Repository_Push
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, NContainer::TCVector<NStr::CStr> const &_Remotes
				, ERepoPushFlag _PushFlags
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Repository_CommitRepos(CGenerateOptions const &_GenerateOptions, ERepoCommitFlag _Flags, uint32 _MaxCommitsPerSection);

		auto f_Action_Repository_ListCommits
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, NStr::CStr const &_From
				, NStr::CStr const &_To
				, ERepoListCommitsFlag _Flags
				, NContainer::TCVector<CWildcardColumn> const &_WildcardColumns
				, NStr::CStr const &_Prefix
				, uint32 _MaxCommitsMainRepo
				, uint32 _MaxCommits
				, uint32 _MaxMessageWidth
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		auto f_Action_Repository_ReleasePackage
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, CReleasePackageOptions const &_Options
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		auto f_Action_Repository_Sign(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, NContainer::TCVector<NStr::CStr> const &_SignCommand)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;
		NConcurrency::TCUnsafeFuture<ERetry> f_Action_Repository_VerifySignatures(CGenerateOptions const &_GenerateOptions, CRepoFilter const &_Filter, bool _bRequireClean);
		auto f_Action_Repository_CheckLicense
			(
				CGenerateOptions const &_GenerateOptions
				, CRepoFilter const &_Filter
				, ECheckLicenseFlag _Flags
				, NStorage::TCSharedPointer<NConcurrency::CCommandLineControl> const &_pCommandLine
			)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		NCommandLine::EAnsiEncodingFlag f_AnsiFlags() const;
		uint32 f_TerminalWidth() const;
		bool f_ShowProgress() const;

		CGitLaunchOptions f_GetGitLaunchOptions(NStr::CStr &&_Command) const;

		void f_RegisterFunctions(NContainer::TCMap<NStr::CStr, CBuiltinFunction> &&_Functions);
		void f_RegisterBuiltinVariables(NContainer::TCMap<CPropertyKey, CTypeWithPosition> &&_Variables) const;
		void f_OutputConsole(NStr::CStr const &_Output, bool _bError = false) const;
		NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> const &f_OutputConsoleFunctor() const;

		static auto fs_ParseUserSettingComment(NStr::CStr const &_Whitespace, NStr::CStr const &_LeadingWhitespace) -> NStorage::TCOptional<CUserSettingComment>;
		static NStr::CStr fs_GetLeadingWhiteSpace(CBuildSystemRegistry const &_Registry);

		static void fs_AddEntityVariableDefinition
			(
				CBuildSystem const *_pBuildSystem
				, CEntity &_DestinationEntity
				, CPropertyKeyReference const &_VariableName
				, CBuildSystemSyntax::CType const &_Type
				, CFilePosition const &_Position
				, NStr::CStr const &_Whitespace
				, NStr::CStr const &_LeadingWhitespace
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
				, EPropertyFlag _Flags
			)
		;
		static void fs_AddEntityUserType
			(
				CEntity &_DestinationEntity
				, NStr::CStr const &_TypeName
				, CBuildSystemSyntax::CType const &_Type
				, CFilePosition const &_Position
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
				, EPropertyFlag _Flags
			)
		;
		CBuildSystemSyntax::CType const *f_GetCanonicalDefaultedType(CEntity &_Entity, CBuildSystemSyntax::CType const *_pType, CFilePosition &o_TypePosition) const;

		CProperty const &f_ExternalProperty(EPropertyType _Type) const;
		void f_ForEachDefaultedBuiltinVariableDefinition
			(
				EPropertyType _Type
				, NFunction::TCFunction<void (CPropertyKey const &_Key, CTypeWithPosition const &_Type)> const &_fOnDefinition
			)
			const
		;

		bool f_EnablePositions() const;
		CBuildSystemUniquePositions *f_EnablePositions(NStorage::TCSharedPointer<CBuildSystemUniquePositions> &o_pPositions) const;
		CBuildSystemUniquePositions *f_EnablePositions(CBuildSystemUniquePositions *_pPositions) const;
		void f_SetEnablePositions();

		bool f_GetDisableOnDemandPositions() const;
		void f_SetDisableOnDemandPositions() const;

		bool f_EnableValues() const;
		void f_SetEnableValues();

		bool f_ApplyRepoPolicy() const;
		bool f_ApplyRepoPolicyPretend() const;
		bool f_ApplyRepoPolicyCreateMissing() const;
		bool f_UpdateLfsReleaseIndexes() const;
		bool f_UpdateLfsReleaseIndexesPretend() const;
		bool f_UpdateLfsReleaseIndexesPruneOrphanedAssets() const;

		CStringCache &f_StringCache() const;

		template <bool tf_bFile>
		NEncoding::CEJsonSorted f_GetDefinedProperties(CEntity &_Entity, EPropertyType _PropertyType, bool &o_bIsFullEval) const;

		NConcurrency::TCFuture<void> f_CheckCancelled() const;
		void f_CheckCancelledException() const;
		NConcurrency::TCUnsafeFuture<NStorage::TCUniquePointer<CBuildSystemLock>> f_Lock(NStr::CStr _LockFile, NStr::CStr _What, CBuildSystemLockSettings _Settings) const;
		NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> f_GetCancelledPointer() const;

		NConcurrency::TCFuture<void> f_SetupGlobalMTool() const;
		NConcurrency::TCFuture<void> f_SetupBootstrapMTool() const;
		NConcurrency::TCFuture<NStr::CStr> f_InstallSignatureVerifier(NStr::CStr _SourceDirectory) const;
		NConcurrency::TCFuture<NStr::CStr> f_GetSignatureVerifier() const;
		void f_SetSignatureTrust(NStorage::TCSharedPointer<CSignatureTrust const> const &_pTrust);
		NStorage::TCSharedPointer<CSignatureTrust const> const &f_GetSignatureTrust() const;

		static auto fs_GetVisualStudioVersions(NStr::CStr &o_Errors, NStr::CStr const &_ProgramData = fg_GetSys()->f_GetEnvironmentVariable("ProgramData"))
			-> NContainer::TCMap<uint32, CVisualStudioVersion>
		;

		// The build system reads it as MToolVersion to detect what the MTool that generates it supports. It equals the
		// MalterlibBootstrapVersion of the bootstrap release that ships the MTool; MTools of releases before 6 report 2.
		static constexpr uint32 mc_MToolVersion = 6;

	private:
		struct CChangePropertiesScope
		{
			inline_always CChangePropertiesScope(CEvaluationContext &_Context, CEvaluatedProperties *_pNewProperties);
			inline_always ~CChangePropertiesScope();

			CEvaluatedProperties *m_pOldProperties;
			CEvaluationContext &m_Context;
		};

		struct CGeneratedFile
		{
			NStr::CStr m_Contents;
			NContainer::TCSet<NStr::CStr> m_Workspaces;
			bool m_bGeneral = false;
			bool m_bAdded = false;
			bool m_bWritten = false; // By this generation; a generation that stops only records the files it wrote
			EGeneratedFileFlag m_Flags = EGeneratedFileFlag_None;
		};

		struct CUserSettingsState
		{
			void f_Parse(CStringCache &o_StringCache);
			CBuildSystemRegistry *f_GetSection(CPropertyKey const &_Section);

			CBuildSystemRegistry m_Registry;
			NContainer::TCSet<CPropertyKey> m_Defined;
			NContainer::TCMap<CPropertyKey, CBuildSystemRegistry *> m_Sections;
			NContainer::TCMap<CPropertyKey, CBuildSystemRegistry const *> m_Properties;
			bool m_bChanged = false;
		};

		struct CGenerateEphemeralState
		{
			NTime::CStopwatch m_Stopwatch{true};
			NStorage::TCUniquePointer<CBuildSystemGenerator> m_pGenerator;
			NStr::CStr m_FileLocation;
			NStr::CStr m_OutputDir;
			NStr::CStr m_RelativeFileLocation;
			NStr::CStr m_GlobalGeneratorStateFileName;
			NStr::CStr m_WorkspaceGeneratorStateFileName;
			NStr::CStr m_EnvironmentStateFile;
			CGeneratorArchiveState m_GlobalState;
			CGeneratorArchiveState m_BeforeGlobalState;
			NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> m_GeneratorValues;
			NStorage::TCUniquePointer<ICGeneratorInterface> m_pLocalGeneratorInterface;
			COnScopeExitShared m_LocalGeneratorInterfaceCleanup;
			NStorage::TCUniquePointer<CBuildSystemLock> m_pGenerationLock;
			bool m_bUseCachedEnvironment = false;
			bool m_bDisableUserSettings = false;
			bool m_bLockGeneration = false; // Set by actions that write the generated build system

			align_cacheline NAtomic::TCAtomic<bool> m_bDependenciesChanged;
		};

		struct CTypeWithPositionReference
		{
			CBuildSystemSyntax::CType const *m_pType;
			CFilePosition m_Position;
		};

		enum EBuiltinFunctionGetProperty
		{
			EBuiltinFunctionGetProperty_GetProperty
			, EBuiltinFunctionGetProperty_HasProperty
			, EBuiltinFunctionGetProperty_HasEntity
		};

		enum EFindFilesFunctionType
		{
			EFindFilesFunctionType_File
			, EFindFilesFunctionType_Directory
			, EFindFilesFunctionType_RecursiveFile
			, EFindFilesFunctionType_RecursiveDirectory
		};

		enum EDoesValueConformToTypeFlag
		{
			EDoesValueConformToTypeFlag_None                = 0
			, EDoesValueConformToTypeFlag_CanApplyDefault   = DMibBit(0)
			, EDoesValueConformToTypeFlag_ConvertFromString = DMibBit(1)
		};

		enum EHandleKeyFlag
		{
			EHandleKeyFlag_None                = 0
			, EHandleKeyFlag_AllowPropertyType = DMibBit(0)
		};

		struct CTypeConformError
		{
			template <typename tf_CStr>
			void f_Format(tf_CStr &o_Str) const;

			NStr::CStr m_Error;
			NContainer::TCVector<NStr::CStr> m_ErrorPath;
		};

		struct CApplyAccessorsHelper;

		struct CWritePropertyContext
		{
			CPropertyKey const &m_Property;
			bool &m_bTypeAlreadyChecked;
			NEncoding::CEJsonSorted *m_pWriteDestination = nullptr;
			NContainer::TCVector<CBuildSystemSyntax::CJsonAccessorEntry> const *m_pAccessors = nullptr;
		};

		struct CCachedFile
		{
			NThread::CLowLevelLock m_Lock;
			NStr::CStr m_Contents;
			NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256> m_pDigest;
			bool m_bRead = false;
		};

		struct CExecuteCommand
		{
			NThread::CLowLevelLock m_Lock;
			NStr::CStr m_Executable;
			NContainer::TCVector<NStr::CStr> m_FunctionParams;
			NContainer::TCVector<NStr::CStr> m_Inputs;
			NStr::CStr m_Result;
			NStr::CStr m_Error;
			bool m_bInitialized = false;
		};

		struct CCMakeGenerateState
		{
			NThread::CMutual m_Lock;
			NException::CExceptionPointer m_pFailure; // Saved exception for callers sharing this generation.
			bool m_bTried = false;
		};

		void fp_SaveStateOfStoppedGeneration(CGenerateEphemeralState const &_GenerateState) const;
		auto fp_GeneratePrepare(CGenerateOptions const &_GenerateOptions, CGenerateEphemeralState &_GenerateState, NFunction::TCFunction<NConcurrency::TCFuture<bool> ()> &&_fPreParse)
			-> NConcurrency::TCUnsafeFuture<ERetry>
		;

		void fp_ParseConfigurationConditions(CBuildSystemRegistry &_Registry, CBuildSystemConfiguration &_Configuration) const;
		void fp_ParseConfigurationType(NStr::CStr const &_Name, CBuildSystemRegistry &_Registry, NContainer::TCMap<NStr::CStr, CConfigurationType> &o_Configurations) const;
		void fp_ParseConditionsAndDebug
			(
				CBuildSystemRegistry &_Registry
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
				, EPropertyFlag &o_Flags
				, NStorage::TCSharedPointer<CCondition> &o_pConditions
			)
			const
		;
		void fp_ParsePropertyValue
			(
				CPropertyKeyReference const &_PropertyKey
				, CEntity &o_Entity
				, CBuildSystemRegistry &_Registry
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
			)
			const
		;
		void fp_ParsePropertyValueDefines
			(
				CPropertyKeyReference const &_PropertyKey
				, CEntity &o_Entity
				, CBuildSystemRegistry &_Registry
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
				, NStr::CStr const &_Namespaces
			)
			const
		;
		CTypeWithPosition const *fp_GetTypeForProperty(CEvalPropertyValueContext &_Context, CPropertyKeyReference const &_VariableName) const;
		CTypeWithPosition const *fp_GetUserTypeWithPositionForProperty(CEvalPropertyValueContext &_Context, NStr::CStr const &_UserType, NStr::CStr &o_Namespace) const;

		auto fp_DoesValueConformToType
			(
				CEvalPropertyValueContext &_Context
				, CBuildSystemSyntax::CType const &_Type
				, CFilePosition const &_TypePosition
				, NEncoding::CEJsonSorted &o_Value
				, EDoesValueConformToTypeFlag _Flags
				, NStr::CStr const &_Namespace
				, CTypeConformError *o_pError = nullptr
				, NFunction::TCFunctionNoAlloc<NStr::CStr ()> const *_pGetErrorContext = nullptr
			)
			const
			-> bool
		;
		void fp_CheckValueConformToPropertyType
			(
				CEvalPropertyValueContext &_Context
				, CPropertyKeyReference const &_Property
				, NEncoding::CEJsonSorted &o_Value
				, CFilePosition const &_Position
				, EDoesValueConformToTypeFlag _Flags
			)
			const
		;
		void fp_CheckValueConformToType
			(
				CEvalPropertyValueContext &_Context
				, CBuildSystemSyntax::CType const &_Type
				, NEncoding::CEJsonSorted &o_Value
				, CFilePosition const &_Position
				, CFilePosition const &_TypePosition
				, NFunction::TCFunctionNoAlloc<NStr::CStr ()> const &_fGetErrorContext
				, EDoesValueConformToTypeFlag _Flags
			)
			const
		;
		CBuildSystemSyntax::CType const *fp_GetCanonicalType(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CType const *_pType, CFilePosition const * &o_pTypePosition) const;
		auto fp_ApplyAccessorsToType
			(
				CEvalPropertyValueContext &_Context
				, CBuildSystemSyntax::CType const *_pType
				, NContainer::TCVector<CBuildSystemSyntax::CJsonAccessorEntry> const &_Accessors
				, CFilePosition const *o_pTypePosition
			)
			const
			-> CBuildSystemSyntax::CType const *
		;
		void fp_ApplyAccessors
			(
				CEvalPropertyValueContext &_Context
				, NContainer::TCVector<CBuildSystemSyntax::CJsonAccessorEntry> const &_Accessors
				, NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Member, bool _bOptionalChain)> const &_fApplyMemberName
				, NFunction::TCFunctionNoAlloc<void (int64 _Index, bool _bOptionalChain)> const &_fApplyArrayIndex
			)
			const
		;
		void fp_ParseProperty
			(
				CEntity &o_Entity
				, CBuildSystemSyntax::CIdentifier const &_Identifier
				, CBuildSystemRegistry &_Registry
				, NStorage::TCSharedPointer<CCondition> const &_pConditions
				, bool _bDefines
			)
			const
		;
		CEntity *fp_ParseEntity(CEntity &_Parent, CBuildSystemSyntax::CIdentifier const &_Identifier, CBuildSystemRegistry &_Registry) const;
		[[noreturn]] static void fsp_ThrowError(CFilePosition const &_Position, NStr::CStr const &_Error);
		[[noreturn]] static void fsp_ThrowError(CFilePosition const &_Position, NStr::CStr const &_Error, NContainer::TCVector<CBuildSystemError> const &_Errors);
		[[noreturn]] static void fsp_ThrowError(CEntity const &_Entity, CFilePosition const &_Position, NStr::CStr const &_Error);
		[[noreturn]] static void fsp_ThrowError(CEntity const &_Entity, CFilePosition const &_Position, NStr::CStr const &_Error, NContainer::TCVector<CBuildSystemError> const &_Errors);
		[[noreturn]] static void fsp_ThrowError(CBuildSystemRegistry const &_Registry, NStr::CStr const &_Error);

		static EPropertyFlag fsp_ParseDebugFlags(CFilePosition const &_Position, NStr::CStr const &_String);

		void fp_HandleKey
			(
				CBuildSystemRegistry &_Registry
				, NFunction::TCFunction<void (CBuildSystemSyntax::CKeyPrefixOperator const &_PrefixOprator)> const &_fOnPrefix
				, NFunction::TCFunction<void (CBuildSystemSyntax::CIdentifier const &_Identifier)> const &_fOnIdentifier
				, ch8 const *_pTypeError
				, EHandleKeyFlag _Flags
			)
			const
		;
		void fp_ParseData(CEntity &_RootEntity, CBuildSystemRegistry &_Registry, NContainer::TCMap<NStr::CStr, CConfigurationType> *_pConfigurations) const;
		auto fp_EvalCondition
			(
				CEntity &_Context
				, CEntity &_OriginalContext
				, CCondition const &_Condition
				, CEvaluationContext &_EvalContext
				, umint _TraceDepth
				, CEvalPropertyValueContext const *_pParentContext
				, CBuildSystemUniquePositions *o_pPositions
			)
			const
			-> bool
		;
		auto fp_EvalConditionSubject
			(
				CEntity &_Context
				, CEntity &_OriginalContext
				, CCondition const &_Condition
				, CEvaluationContext &_EvalContext
				, umint _TraceDepth
				, EConditionType _ConditionType
				, CEvalPropertyValueContext const *_pParentContext
				, CBuildSystemUniquePositions *o_pPositions
			)
			const
			-> bool
		;
		auto fp_EvaluateEntityProperty
			(
				CEntity &_Entity
				, CEntity &_OriginalEntity
				, CPropertyKeyReference const &_Key
				, CEvaluationContext &_EvalContext
				, CBuildSystemPropertyInfo &o_PropertyInfo
				, CFilePosition const &_FallbackPosition
				, CEvalPropertyValueContext const *_pParentContext
				, bool _bMoveCache
			)
			const
			-> CValuePotentiallyByRef
		;
		auto fp_EvaluateRootValue(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CRootValue const &_Value, CPropertyKey const *_pProperty, bool &o_bTypeAlreadyChecked) const
			-> CValuePotentiallyByRef
		;

		CValuePotentiallyByRef fp_EvaluatePropertyValue(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CValue const &_Value, CWritePropertyContext *_pWriteContext) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueObject(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CObject const &_Value) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueArray(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CArray const &_Value) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueWildcardString(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CWildcardString const &_Value) const;
		NStr::CStr fp_EvaluatePropertyValueEvalString(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CEvalString const &_Value) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueExpression(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CExpression const &_Value) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueExpressionAppend(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CExpressionAppend const &_Value) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueTernary(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CTernary const &_Value) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValuePrefixOperator(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CPrefixOperator const &_Value) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueBinaryOperator(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CBinaryOperator const &_Value) const;
		static auto fsp_CompareValueRecursive
			(
				NEncoding::CEJsonSorted const &_Left
				, NEncoding::CEJsonSorted const &_Right
				, EConditionType _ConditionType
				, NFunction::TCFunctionNoAlloc<void (NStr::CStr const &_Error)> const &_fOnError
			)
			-> bool
		;

		void fp_EvaluatePropertyValueFunctionCallCollectParams
			(
				CEvalPropertyValueContext &_Context
				, CBuildSystemSyntax::CFunctionCall const &_Value
				, CBuildSystemSyntax::CFunctionType const &_FunctionType
				, NFunction::TCFunctionNoAlloc<void (NEncoding::CEJsonSorted &&_Param, CBuildSystemSyntax::CFunctionParameter const &_FunctionParam, bool _bEllipsis, bool _bAddDefault)>
				const &_fConsumeParam
				, CFilePosition const &_TypePosition
			)
			const
		;
		auto fp_EvaluatePropertyValueFunctionCallBuiltin(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CFunctionCall const &_Value, CBuiltinFunction const *_pFunction) const
			-> NEncoding::CEJsonSorted
		;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueFunctionCall(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CFunctionCall const &_Value, bool _bMoveCache) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueParam(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CParam const &_Value) const;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueIdentifierReference(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CIdentifierReference const &_Value) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueIdentifier(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CIdentifier const &_Value, bool _bMoveCache) const;
		CValuePotentiallyByRef fp_EvaluatePropertyValueJsonAccessor(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CJsonAccessor const &_Value) const;
		auto fp_EvaluatePropertyValueOperator(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::COperator const &_Value, CWritePropertyContext *_pWriteContext) const
			-> NEncoding::CEJsonSorted
		;
		NEncoding::CEJsonSorted fp_EvaluatePropertyValueDefine(CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CDefine const &_Value) const;
		auto fp_EvaluatePropertyValueAccessors
			(
				CEvalPropertyValueContext &_Context
				, CValuePotentiallyByRef &&_Value
				, NContainer::TCVector<CBuildSystemSyntax::CJsonAccessorEntry> const &_Accessors
			)
			const
			-> CValuePotentiallyByRef
		;

		void fp_EvaluateDataRecursive(CEntity &_Entity) const;
		void fp_EvaluateDataRecursive(CEntity &_Entity, NContainer::TCSet<CEntity *> &o_Deleted) const;
		void fp_EvaluateAllProperties(CEntity &_Entity, bool _bDoTypeChecks) const;
		NContainer::TCVector<NContainer::TCVector<CConfigurationTuple>> fp_EvaluateConfigurationTuples(NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues) const;
		auto fp_EvaluateData
			(
				CBuildSystemData &_Destination
				, NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_InitialValues
				, CEntity const *_pStartEntity
				, bool _bCopyTree
				, bool _bAllChildren
			)
			const
			-> CEntity const *
		;
		void fp_EvalGlobalWorkspaces(CBuildSystemData &_Destination, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> &_Targets) const;
		auto fp_EvaluateTargetsInWorkspace(CBuildSystemData &_Destination, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> const &_Targets, CEntity &_Workspace) const
			-> NContainer::TCMap<CEntity *, NContainer::TCSet<NStr::CStr>>
		;
		CEntity *fp_FindChildTarget(CEntity &_Entity, CEntityKey const &_EntityKey) const;
		void fp_EvaluateTarget
			(
				CBuildSystemData &_Destination
				, NContainer::TCMap<NStr::CStr, CEntityMutablePointer> const &_Targets
				, NContainer::TCLinkedList<CEntity *> &_ToEval
				, CEntity &_Entity
				, NContainer::TCSet<NStr::CStr> &_AlreadyAddedGroups
			)
			const
		;
		void fp_UpdateDependenciesNames(CEntity *_pTargetOuterEntity) const;
		void fp_EvaluateWorkspace(CBuildSystemData &_Destination, CEntity &_Entity) const;
		void fp_UsedExternal(CPropertyKeyReference const &_PropertyKey) const;
		NStr::CStr fp_GetUsedExternalValue(NStr::CStr const &_Name) const;
		void fp_UsedPerforceRegistrySetting(NStr::CStr const &_Name) const;
		auto fp_GenerateFiles
			(
				CBuildSystemData &_BuildSystemData
				, CEntity &_Entity
				, bool _bRecursive
				, EEntityType _Type
				, CPropertyKeyReference const *_pConditionalProperty
				, bool _bConditional
			)
			const
			-> bool
		;
		auto fp_AddEntity
			(
				CEntity const &_Entity
				, CEntity &_ParentEntity
				, CEntityKey const &_NewKey
				, CEntity *_pInsertAfter
				, NContainer::TCMap<CPropertyKey, CEvaluatedProperty> const *_pExtraProperties
			)
			const
			-> CEntity *
		;
		CEntity *fp_ExpandEntity(CEntity &_Entity, CEntity &_ParentEntity, NContainer::TCVector<CEntity *> *o_pCreated, bool &o_bChanged) const;
		void fp_ExpandImport(CEntity &_Entity, CEntity &_ParentEntity, CBuildSystemData &_BuildSystemData) const;
		CBuildSystemData::CImportData fp_ExpandImportCMake(CEntity &_Entity, CEntity &_ParentEntity, CBuildSystemData &_BuildSystemData) const;
		CBuildSystemData::CImportData fp_ExpandImportCMake_FromGeneratedDirectory(CEntity &_Entity, CBuildSystemData &_BuildSystemData, NStr::CStr const &_Directory) const;
		void fp_TracePropertyEval(bool _bSuccess, CEntity const &_Entity, CPropertyKey const &_PropertyKey, CProperty const &_Property, NEncoding::CEJsonSorted const &_Value) const;

		NConcurrency::TCUnsafeFuture<void> fp_WriteProposedSignaturePolicies();
		NConcurrency::TCUnsafeFuture<NStorage::TCUniquePointer<CBuildSystemLock>> fp_LockRepositories();
		NConcurrency::TCUnsafeFuture<ERetry> fp_HandleRepositories(NContainer::TCMap<CPropertyKey, NEncoding::CEJsonSorted> const &_Values);
		void fp_SetBaseBranch(NStr::CStr const &_Branch, NStr::CStr const &_BaseBranch);
		void fp_CheckStrictUserSettings();
		void fp_AddUserSettingsPreprocessorValues(CBuildSystemRegistry &_Registry);
		void fp_CheckPreprocessorDecisions(CEntity &_RootEntity, CConfiguration const &_Configuration) const;
		void fp_UsePreprocessorConditionNames(NContainer::TCVector<CBuildSystemPreprocessorDecision> const &_Decisions) const;
		bool fp_LfsDedupEnabled();
		NConcurrency::TCUnsafeFuture<ERetry> fp_BranchRootRepo(CGenerateEphemeralState &_GenerateState, NStorage::TCOptional<NStr::CStr> const &_Branch, ERepoBranchFlag _Flags);
		NConcurrency::TCUnsafeFuture<ERetry> fp_ForceBranchRepos(CRepoFilter const &_Filter, NStorage::TCOptional<NStr::CStr> const &_Branch, ERepoBranchFlag _Flags);

		void fp_SaveEnvironment();

		void fp_RegisterBuiltinFunctions();
		void fp_RegisterBuiltinFunctions_Execute();
		void fp_RegisterBuiltinFunctions_List();
		void fp_RegisterBuiltinFunctions_Windows();
		void fp_RegisterBuiltinFunctions_File();
		void fp_RegisterBuiltinFunctions_Misc();
		void fp_RegisterBuiltinFunctions_Color();
		void fp_RegisterBuiltinFunctions_Compare();
		void fp_RegisterBuiltinFunctions_Path();
		void fp_RegisterBuiltinFunctions_Property();
		void fp_RegisterBuiltinFunctions_String();

		void fp_RegisterBuiltinVariables();

		NStr::CStr fp_BuiltinFunction_ExpandPath(CEvalPropertyValueContext const &_Context, NStr::CStr const &_Path) const;
		auto fp_BuiltinFunction_FindFiles(CEvalPropertyValueContext &_Context, NContainer::TCVector<NEncoding::CEJsonSorted> &&_Params, EFindFilesFunctionType _Function) const
			-> NEncoding::CEJsonSorted
		;
		auto fp_BuiltinFunction_GetProperty
			(
				CEvalPropertyValueContext &_Context
				, NContainer::TCVector<NEncoding::CEJsonSorted> &&_Params
				, EBuiltinFunctionGetProperty _Function
				, CEvalPropertyValueContext const *_pParentContext
			)
			const
			-> NEncoding::CEJsonSorted
		;

		CBuildSystemSyntax::CIdentifier fp_IdentifierFromJson(CBuildSystem::CEvalPropertyValueContext &_Context, NEncoding::CEJsonSorted const &_Value, bool _bSupportEntityType) const;
		auto fp_BuiltinFunction_OverridingType
			(
				CBuildSystem::CEvalPropertyValueContext &_Context
				, NContainer::TCVector<NEncoding::CEJsonSorted> &&_Params
				, bool _bPositions
				, bool _bType
			)
			const
			-> NEncoding::CEJsonSorted
		;

		NEncoding::CEJsonSorted fp_SwitchValuesLazy(ESwitchType _Type, CBuildSystem::CEvalPropertyValueContext &_Context, CBuildSystemSyntax::CFunctionCall const &_FunctionCall) const;

		mutable NThread::CLowLevelLock mp_CachedFilesLock;
		mutable NContainer::TCMap<NStr::CStr, CCachedFile> mp_CachedFiles;

		mutable NThread::CLowLevelLock mp_ExecuteCommandsLock;
		mutable NContainer::TCMap<NStr::CStr, CExecuteCommand> mp_ExecuteCommands;

		mutable NThread::CLowLevelLock mp_PerforceRootExcludedLock;
		mutable NStorage::TCOptional<NContainer::TCVector<NStr::CStr>> mp_PerforceRootExcluded; // Listed once per run

		mutable NThread::CLowLevelLock mp_PerforceRegistryLock;
		mutable NStorage::TCOptional<NPerforce::CPerforceIgnore::CRegistrySettings> mp_PerforceRegistry; // Cached for the duration of the run.
		mutable NContainer::TCSet<NStr::CStr> mp_UsedPerforceRegistrySettings;                           // Access under mp_PerforceRegistryLock.

		FOutputConsole mp_fOutputConsole;

		NContainer::TCMap<NStr::CStr, CBuiltinFunction> mp_BuiltinFunctions;
		mutable NContainer::TCMap<CPropertyKey, CTypeWithPosition> mp_BuiltinVariablesDefinitions;
		mutable NContainer::TCSet<CTypeWithPosition const *> mp_DefaultedBuiltinVariablesDefinitions[EPropertyType_Max];
		CTypeWithPosition mp_TypeForPropertyAny;

		CGenerateOptions mp_GenerateOptions;
		umint mp_MaxRepoWidth = 0;
		bool mp_bNoReconcileOptions = false;
		bool mp_bForceUpdate = false;
		bool mp_bSigningRepositories = false;                                                     // Defer verification to repo-sign so the old policy cannot quarantine new files
		bool mp_bLoadFailed = false;                                                              // Only part of the build system loaded
		NContainer::TCMap<NStr::CStr, CSignatureVerificationConfig> mp_ProposedSignaturePolicies; // Keyed by repository directory
		bool mp_bSingleThreaded = false;
		bool mp_bApplyRepoPolicy = false;
		bool mp_bApplyRepoPolicyPretend = true;
		bool mp_bApplyRepoPolicyCreateMissing = false;
		bool mp_bUpdateLfsReleaseIndexes = false;
		bool mp_bUpdateLfsReleaseIndexesPretend = false;
		bool mp_bUpdateLfsReleaseIndexesPruneOrphanedAssets = false;

		align_cacheline mutable NThread::CMutualManyRead mp_SourceFilesLock;
		mutable NContainer::TCMap<NStr::CStr, NStorage::TCSharedPointer<NCryptography::CHashDigest_SHA256>> mp_SourceFiles;
		CFindCache mp_FindCache;
		CBuildSystemRegistry mp_Registry;

		CBuildSystemData mp_Data;
		CProperty mp_ExternalProperty[EPropertyType_Max];

		mutable CStringCache mp_StringCache;

		mutable NStorage::TCPointer<ICGeneratorInterface> mp_pGeneratorInterface;

		mutable CUserSettingsState mp_UserSettingsLocal;
		mutable CUserSettingsState mp_UserSettingsGlobal;

		align_cacheline mutable NThread::CMutualManyRead mp_UsedExternalsLock;
		mutable NContainer::TCSet<CPropertyKey> mp_UsedExternals;

		NEncoding::CEJsonSorted mp_FileLocation;
		NEncoding::CEJsonSorted mp_BaseDir;
		NStr::CStr mp_OutputDir;

		NTime::CTime mp_Now;
		NTime::CTime mp_NowUTC;

		NStr::CStr mp_UserSettingsFileLocal;
		NStr::CStr mp_UserSettingsFileGlobal;
		bool mp_bDisableGlobalUserSettings = false; // From MalterlibDisableGlobalUserSettings in the environment
		NEncoding::CEJsonSorted mp_FileLocationFile;
		NEncoding::CEJsonSorted mp_GeneratorStateFileName;
		NEncoding::CEJsonSorted mp_MToolExe;
		NEncoding::CEJsonSorted mp_CMakeRoot;
		NEncoding::CEJsonSorted mp_MalterlibExe;

		CSystemEnvironment mp_SaveEnvironment;
		CSystemEnvironment mp_Environment;
		CBuildSystemPreprocessorValues mp_PreprocessorValues;
		NContainer::TCVector<CBuildSystemPreprocessorDecision> mp_PreprocessorDecisions;
		NStr::CStr mp_GenerateWorkspace;
		mutable NAtomic::TCAtomic<bool> mp_bFileChanged;

		align_cacheline mutable NThread::CMutual mp_GeneratedFilesLock;
		mutable NContainer::TCMap<NStr::CStr, CGeneratedFile> mp_GeneratedFiles;

		align_cacheline mutable NThread::CMutual mp_CMakeGenerateLock;

		mutable NContainer::TCMap<NStr::CStr, CCMakeGenerateState> mp_CMakeGenerateState;
		mutable NContainer::TCMap<NStr::CStr, NStr::CStr> mp_CMakeGenerated;
		mutable NContainer::TCMap<NStr::CStr, NStr::CStr> mp_CMakeGeneratedContents;
		mutable NAtomic::TCAtomic<umint> mp_LogSequence;

		mutable NConcurrency::CSequencer mp_SetupGlobalMToolSequencer{"Setup global MTool"};
		mutable CSignatureVerifier mp_SignatureVerifier; // Access under mp_SetupGlobalMToolSequencer
		NStorage::TCSharedPointer<CSignatureTrust const> mp_pSignatureTrust;

		NFile::EFileAttrib mp_SupportedAttributes = NFile::CFile::fs_GetSupportedAttributes();
		NFile::EFileAttrib mp_ValidAttributes = NFile::CFile::fs_GetValidAttributes();
		bool mp_bDebugFileLocks = fg_GetSys()->f_GetEnvironmentVariable("MalterlibBuildSystemDebugFileLocks", "false") == gc_ConstString_true.m_String;
		NCommandLine::EAnsiEncodingFlag mp_AnsiFlags = NCommandLine::EAnsiEncodingFlag_None;
		uint32 mp_TerminalWidth = 0;
		bool mp_bShowProgress = true;
		bool mp_bEnablePositions = false;
		bool mp_bEnableValues = false;
		mutable NAtomic::TCAtomic<bool> mp_bGlobalMToolAlreadySetup = false;
		mutable NAtomic::TCAtomic<bool> mp_bBootstrapMToolAlreadySetup = false;
		mutable NAtomic::TCAtomic<bool> mp_bDisableOnDemandPositions = false;

		mutable NAtomic::TCAtomic<umint> mp_nExecuteLaunches;

		NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> mp_pCancelled;
	};
}

#include "Malterlib_BuildSystem.hpp"
#include "Malterlib_BuildSystem_Property.hpp"

#ifndef DMibPNoShortCuts
using namespace NMib::NBuildSystem;
#endif

#endif

#include "Malterlib_BuildSystem_ValuePotentiallyByRef.hpp"
#include "Malterlib_BuildSystem_FilePosition.hpp"
#include "Malterlib_BuildSystem_GeneratorSettings.h"
