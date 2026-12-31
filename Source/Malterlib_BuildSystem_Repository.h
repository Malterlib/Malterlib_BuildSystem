// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_BuildSystem_SignaturePolicy.h"
#include "Malterlib_BuildSystem_BootstrapPackage.h"
#include "Malterlib_BuildSystem.h"
#include "Malterlib_BuildSystem_RepositoryEditor.h"
#include <Mib/Process/ProcessLaunch>
#include <Mib/Process/ProcessLaunchActor>
#include <Mib/Encoding/EJson>
#include <Mib/Concurrency/ActorSequencerActor>
#include <Mib/CommandLine/AnsiEncoding>
#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Time/Stopwatch>

namespace NMib::NBuildSystem::NRepository
{
	DMibImpErrorClassDefine(CExceptionBuildSystemReconcileHelp, NException::CException);

#define DMibErrorBuildSystemReconcileHelp(d_Description) DMibImpError(NMib::NBuildSystem::NRepository::CExceptionBuildSystemReconcileHelp, d_Description)
#define DMibErrorInstanceBuildSystemReconcileHelp(d_Description) DMibImpErrorInstance(NMib::NBuildSystem::NRepository::CExceptionBuildSystemReconcileHelp, d_Description)

	struct CColors : public CAnsiEncoding
	{
		CColors(EAnsiEncodingFlag _AnsiFlags);

		NStr::CStr f_RepositoryName() const;
		NStr::CStr f_ChangedBranchName(CStr const &_Name) const;
		NStr::CStr f_BranchName() const;

		NStr::CStr f_ToCommit() const;
		NStr::CStr f_ToPush() const;
		NStr::CStr f_ToPull() const;
	};

	enum EOutputType
	{
		EOutputType_Normal
		, EOutputType_Warning
		, EOutputType_Error
	};

	struct CReleasePackage
	{
		struct CBootstrap
		{
			auto operator <=> (CBootstrap const &_Right) const noexcept = default;

			NBootstrapPackage::CIdentity m_Identity;
			TCVector<CStr> m_SignatureCAs; // Files with the trusted roots
			TCVector<CStr> m_PostQuantumCAs;
			TCVector<CStr> m_TimestampCAs;
		};

		struct CPackage
		{
			CStr m_PackageName;
			TCVector<CStr> m_Files;
			TCVector<CStr> m_CompressArguments;
			CStr m_MToolFile; // Empty when the package has no MTool to check
			TCOptional<CBootstrap> m_Bootstrap;
			uint32 m_MToolVersion = 0;
			bool m_bCompress = false;
		};

		CStr m_ReleaseName;
		CStr m_Description;
		CStr m_SourceReference;
		TCVector<CPackage> m_Packages;
		bool m_bMakeLatest = true;
	};

	struct CRemoteProperties
	{
		CStr m_URL;
		CStr m_DefaultBranch;
		CEJsonSorted m_Policy;
		TCOptional<CReleasePackage> m_ReleasePackage;
		TCVector<CStr> m_ExtraFetchSpecs;
		bool m_bLfsReleaseStore = false;
		bool m_bApplyPolicy = false;
		bool m_bApplyPolicyPretend = false;
		bool m_bTagPreviousOnForcePush = true;
	};

	struct CRemote
	{
		struct CCompare
		{
			CStr const &operator () (CRemote const &_Node);
		};

		CRemote(CStr const &_Name);

		CStr const m_Name;
		CRemoteProperties m_Properties;
		bool m_bCanPush = true;
		TCAVLLink<> m_Link;

	private:
		friend struct TCLinkedListMember<CRemote>;

		CRemote(CRemote const &_Other);
		CRemote(CRemote &&_Other);
	};

	enum class EGitIgnoreType : uint32
	{
		mc_GitIgnore          // Use .gitignore in parent directory
		, mc_GitInfoExclude   // Use .git/info/exclude
		, mc_CoreExcludesFile // Use core.excludesFile (BuildSystem/.localgitignore)
	};

	struct CHooksConfig
	{
		TCMap<CStr, TCVector<CStr>> m_Hooks;
		TCVector<CStr> m_HelperFiles;
	};

	struct CRepoCommitOptions
	{
		CStr m_MessageHeader;
		CStr m_TransformScript;
	};

	struct CRemotes
	{
		CRemotes() = default;
		CRemotes(CRemotes const &_Other);
		CRemotes(CRemotes &&_Other) = default;
		CRemotes &operator = (CRemotes const &_Other);
		CRemotes &operator = (CRemotes &&_Other) = default;

		CRemote &operator [] (CStr const &_Name);

		TCLinkedList<CRemote> m_OrderedRemotes;
		TCAVLTree<&CRemote::m_Link, CRemote::CCompare> m_Remotes;
	};

	struct CRepository
	{
		CRepository(CStr const &_Name);
		CRepository(CRepository const &_Other) = default;
		CRepository(CRepository &&_Other) = default;

		CRepository &operator = (CRepository const &_Other) = default;
		CRepository &operator = (CRepository &&_Other) = default;

		CStr const &f_GetName() const;

		CStr f_GetIdentifierName(CStr const &_BasePath, CStr const &_Root) const;

		CStr m_Name;
		CStr m_Identity;
		CStr m_Location;
		CStr m_ConfigFile;
		TCVector<CStr> m_AdditionalConfigFiles;
		CStr m_StateFile;
		CStr m_DefaultUpstreamBranch;
		CStr m_SubmoduleName;
		CStr m_Type;
		CStr m_UserName;
		CStr m_UserEmail;
		TCSet<CStr> m_Tags;
		CRemotes m_Remotes;
		TCSet<CStr> m_ProtectedBranches;
		TCSet<CStr> m_ProtectedTags;
		CFilePosition m_Position;

		CRemoteProperties m_OriginProperties;

		bool m_bSubmodule = false;
		bool m_bExcludeFromSeen = false;
		bool m_bLeaveWhenRemoved = false;  // Repository.ReconcileRemoved "Leave"
		bool m_bFormat = false;            // The repository's sources are formatted by 'mib format'.
		bool m_bTidy = false;              // The repository's sources are checked by 'mib tidy' and the checks plugin.
		TCVector<CStr> m_TidyIncludeFiles; // Wildcards relative to the repository: the files checked, or all when empty.
		TCVector<CStr> m_TidyExcludeFiles; // Wildcards relative to the repository: the files not checked.
		bool m_bBootstrapSource = false;
		bool m_bUpdateSubmodules = false;
		EGitIgnoreType m_GitIgnoreType = EGitIgnoreType::mc_GitIgnore;
		CEJsonSorted m_License;
		bool m_bCheckLicense = false;
		bool m_bPerforceRoot = false;      // The made-up entry of a Perforce root, whose files are listed without git
		TCOptional<CHooksConfig> m_HookConfig;
		TCOptional<CSignatureVerificationConfig> m_SignatureVerification;
		TCOptional<CRepoCommitOptions> m_RepoCommitOptions;
	};

	struct CRepositoryDynamicInfo
	{
		CStr m_DataDir;
		CStr m_CommonDir;
	};

	struct CReposLocation
	{
		CStr const &f_GetPath() const;

		TCMap<CStr, CRepository> m_Repositories;
	};

	struct CRepositoryConfig
	{
		CStr m_Hash;
		CStr m_Key; // The key exactly as it is in the file; empty for an entry that wasn't read from one
		bool m_bExternalPath = false;
	};

	struct CConfigFile
	{
		CRepositoryConfig const *f_GetConfig(CRepository const &_Repo, CStr const &_BasePath);

		TCMap<CStr, CRepositoryConfig> m_Configs;
		CStr m_LineEndings = "\n";
		bool m_bIsStateFile = false;
	};

	// Where a repository is pinned, with paths relative to the root of the checkout
	struct CRepositoryPinLocation
	{
		CStr m_Parent;    // The repository whose tree has the config file
		CStr m_ConfigFile;
		CStr m_ConfigKey; // The key that pins the repository, exactly as the config file has it
		CStr m_Pin;       // The hash pinned there; empty when the file has no entry for the repository
	};

	// A change to a repository's working tree that the verify hook gets before update-repos writes it
	struct CVerifyHookEntry
	{
		CJsonOrdered f_ToJson() const;

		CStr m_Path; // Relative to the root
		CStr m_Url;
		CStr m_From; // The commit on disk; empty for a repository that has no working tree yet
		CStr m_To;   // The commit that will be on disk
		CStr m_Parent;
		CStr m_ConfigFile;
		CStr m_ConfigKey;
		bool m_bNew = false;
		bool m_bSubmodule = false;
	};

	// The repositories of one level of update-repos, which wait for each other at each phase, so that the verify hook gets
	// one batch for the level's repositories and then one for their submodules
	struct CVerifyHookLevel
	{
		enum EPhase : umint
		{
			EPhase_Repositories
			, EPhase_Submodules
			, EPhase_Count
		};

		struct CPhase
		{
			TCVector<CVerifyHookEntry> m_Entries;
			TCVector<TCPromise<void>> m_Waiting;
			umint m_nArrived = 0;
		};

		CVerifyHookLevel
			(
				CStr const &_Command
				, CStr const &_BaseDir
				, TCSharedPointer<TCAtomic<uint32>> const &_pBatch
				, TCSharedPointer<TCAtomic<bool>> const &_pCancelled
				, umint _nRepositories
			)
		;

		CStr m_Command;
		CStr m_BaseDir;
		TCSharedPointer<TCAtomic<uint32>> m_pBatch;
		TCSharedPointer<TCAtomic<bool>> m_pCancelled; // The command's cancellation, which stops a running hook
		umint m_nRepositories = 0;
		CExceptionPointer m_pRefusal;                 // The refusal of a batch of the level, which every later phase of it gets; under m_Lock

		CMutual m_Lock;
		CPhase m_Phases[EPhase_Count];
	};

	// A repository's place at the gates of its level. Going out of scope arrives at the phases it didn't reach, so the other
	// repositories don't wait for it.
	struct CVerifyHookRepository
	{
		CVerifyHookRepository(TCSharedPointer<CVerifyHookLevel> const &_pLevel);
		CVerifyHookRepository(CVerifyHookRepository const &_Other) = delete;
		~CVerifyHookRepository();

		CVerifyHookRepository &operator = (CVerifyHookRepository const &_Other) = delete;

		void f_Leave();

		TCFuture<void> f_Verify(CVerifyHookLevel::EPhase _Phase, TCVector<CVerifyHookEntry> &&_Entries);

		TCSharedPointer<CVerifyHookLevel> m_pLevel;
		CStr m_VerifiedTo;                      // The commit the repository batch allowed
		TCMap<CStr, CStr> m_VerifiedSubmodules; // The commit the submodule batch allowed, by location, for retries of the checkout
		umint m_iNextPhase = 0;
	};

	struct CMainRepoInfo
	{
		CStr m_Location;
		CStr m_DataDir;
		CStr m_CommonDir;
		CStr m_Branch;
		CStr m_DefaultBranch;
		TCVector<CStr> m_LocalBranches;
		bool m_bIsWorktree = false;
		bool m_bIsValid = false;
	};

	struct CMainRepoBranchInfo
	{
		CStr m_Branch;
		CStr m_DefaultBranch;
		CStr m_BaseBranch; // The branch the root's branch is based on, from .malterlib-base; empty when none is set
	};

	// The repositories that a build system saw the last time it updated them, in RepositoryState.json in its output directory
	struct CRepositoryState
	{
		static CRepositoryState fs_Read(CStr const &_StateFile);

		TCSet<CStr> m_SeenRepositories; // Relative to the checkout
		TCSet<CStr> m_LeaveWhenRemoved; // The seen repositories that set Repository.ReconcileRemoved "Leave"
	};

	// The generated build systems of a checkout and the repositories that each saw last, in BuildSystem/BuildSystems.json.
	// The checkout needs the repositories that any of its build systems sees.
	struct CBuildSystemsRegistry
	{
		static CStr fs_File(CStr const &_BaseDir);
		static CStr fs_Name(CStr const &_BaseDir, CStr const &_OutputDir);
		static CStr fs_OutputDir(CStr const &_BaseDir, CStr const &_Name);
		static CBuildSystemsRegistry fs_Read(CStr const &_BaseDir);
		void f_Write(CStr const &_BaseDir) const;

		TCMap<CStr, CRepositoryState> m_BuildSystems; // By output directory, relative to the checkout when it is inside it
		CRepositoryState m_Orphaned;                  // Seen by build systems that are gone, and not reconciled yet
		TCSet<CStr> m_KeptRepositories;               // Removed and left on disk, so that --ignore-leave can reconcile them again
	};

	struct CStateHandler
	{
		CStateHandler
			(
				CStr const &_BasePath
				, CStr const &_OutputDir
				, EAnsiEncodingFlag _AnsiFlags
				, NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> const &_fOutputConsole
			)
		;

		void f_SetHash(CStr const &_FileName, CStr const &_RepoPath, CStr const &_Hash, CStr const &_Identifier, bool _bIsStateFile);
		CStr f_GetHash(CStr const &_FileName, CStr const &_RepoPath, CStr const &_Identifier, bool _bIsStateFile);
		CRepositoryConfig f_GetConfig(CStr const &_FileName, CStr const &_RepoPath, CStr const &_Identifier, bool _bIsStateFile);
		TCMap<CStr, CConfigFile> const &f_GetNewFiles();
		TCMap<CStr, CConfigFile> f_GetMergedFiles();
		bool f_AddGitIgnore(CStr const &_FileName, CBuildSystem const &_BuildSystem, EGitIgnoreType _GitIgnoreType);
		static CConfigFile fs_ParseConfigFile(CStr const &_Contents, CStr const &_FileName);
		CLowLevelRecursiveLock &f_ConsoleOutputLock();
		void f_ConsoleOutput(CStr const &_Output, bool _bError = false);
		CRepositoryState f_GetLastRepositoryState();
		EAnsiEncodingFlag f_AnsiFlags() const;
		TCFuture<CActorSubscription> f_SequenceConfigChanges(CStr const &_Path);
		TCFuture<CActorSubscription> f_SequenceLfsReleaseIndexUpdates();
		TCFuture<CActorSubscription> f_SequencePolicyApplies();
		bool f_UpdateCoreExcludesFileLocation(CStr const &_Path);
		void f_IncrementBranchCreated(CStr const &_FromBranch, CStr const &_ToBranch, CStr const &_Repository);
		void f_IncrementBranchSwitched(CStr const &_FromBranch, CStr const &_ToBranch, CStr const &_Repository);
		void f_OutputBranchSwitchSummary(umint _MaxRepoWidth);
		void f_NotePretendPolicyOutput();
		void f_OutputPretendPolicyReminder();
		CLowLevelRecursiveLock &f_OutputConsoleLock();

	private:
		struct CBranchTransition
		{
			auto operator <=> (CBranchTransition const &_Other) const = default;

			CStr m_FromBranch;
			CStr m_ToBranch;
			bool m_bCreated = false;
		};

		CConfigFile const &fp_GetConfigFile(CStr const &_FileName, bool _bIsStateFile);
		bool fp_IsPerforceRoot(CBuildSystem const &_BuildSystem);

		CStr const mp_BasePath;
		CStr const mp_OutputDir;
		CLowLevelRecursiveLock mp_Lock;
		TCMap<CStr, CConfigFile> mp_ConfigFiles;
		TCMap<CStr, CConfigFile> mp_NewConfigFiles;
		TCSet<CStr> mp_GitIgnores;
		TCMap<CStr, CStr> mp_LastSeenRepositories;
		CLowLevelRecursiveLock mp_ConsoleOutputLock;
		EAnsiEncodingFlag mp_AnsiFlags;
		NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> mp_fOutputConsole;

		CLowLevelRecursiveLock mp_GitConfigSequencersLock;
		TCMap<CStr, CSequencer> mp_GitConfigSequencers;
		CSequencer mp_LfsReleaseIndexUpdateSequencer{"LFS release index updates", 8};
		// A repository's policy is applied one request at a time, and this many keep the hosting provider's request limits busy,
		// so that repositories finish one after another instead of all of them at the end
		CSequencer mp_PolicyApplySequencer{"Policy applies", 4};

		CLowLevelRecursiveLock mp_CoreExcludesFileLocationLock;
		TCSet<CStr> mp_CoreExcludesFileLocationUpdated;

		CLowLevelLock mp_IsPerforceRootLock;
		TCOptional<bool> mp_IsPerforceRoot;

		CLowLevelRecursiveLock mp_BranchTransitionsLock;
		TCMap<CBranchTransition, TCVector<CStr>> mp_BranchTransitions;

		NAtomic::TCAtomic<bool> mp_bAnyPretendPolicyOutput;
	};

	struct CGitLaunches
	{
		struct CDeferredOutput
		{
			TCVector<CStr> m_Lines;
			EOutputType m_OutputType = EOutputType_Normal;
		};

		using CLaunchSequencer = TCSequencer<CProcessLaunchActor::CSimpleLaunchResult>;

		struct COwner;
		struct CState
		{
			CState(CBuildSystem::CGitLaunchOptions const &_Options, CStr const &_ProgressDescription);
			~CState();

			void f_OutputState() const;
			void f_ConsoleOutput(CStr const &_Output, bool _bError = false) const;

			CIntrusiveRefCount m_RefCount;

			CMutual m_Lock;
			CStr m_BaseDir;
			CStr m_InvocationCommand;
			TCActor<> m_OutputActor{fg_Construct()};
			TCMap<umint, TCActor<CProcessLaunchActor>> m_Launches;
			TCMap<umint, zbool> m_LaunchesAborted;
			TCMap<CStr, CStr> m_RepoNames;
			TCAtomic<umint> m_nDoneRepos = 0;
			CStr m_ProgressDescription;
			CStopwatch m_Stopwatch{true};
			fp64 m_ProgressDelay = 0.0;

			CMutual m_DeferredOutputLock;
			TCMap<CStr, TCVector<CDeferredOutput>> m_DeferredOutput;
			TCVector<TCSet<CStr>> m_OutputOrder;

			CLaunchSequencer m_LaunchSequencer{"GitLaunches State LaunchSequencer", fs_GitConcurrency()};

			mutable CMutual m_ConsoleOutputLock;
			mutable fp64 m_LastProgressOutputTime = 0.0;
			mutable bool m_bOutputStatusDone = false;

			umint m_LaunchID = 0;
			umint m_LongestRepo = 0;
			TCAtomic<umint> m_nRepos = 0;
			EAnsiEncodingFlag m_AnsiFlags;
			uint32 m_TerminalWidth = 0;
			bool m_bShowProgress = true;
			NFunction::TCFunction<void (NStr::CStr const &_Output, bool _bError)> m_fOutputConsole;

			NStorage::TCSharedPointer<TCAtomic<bool>> m_pCancelled;

			CActorSubscription m_CheckAbortTimer;

			bool m_bInited = false;
		};

		struct COwner
		{
			COwner(TCSharedPointer<CState> const &_pState);
			~COwner();

			TCSharedPointer<CState> m_pState;
		};

		CGitLaunches(CBuildSystem::CGitLaunchOptions const &_Options, CStr const &_ProgressDescription);
		CGitLaunches(CGitLaunches const &_Other);
		CGitLaunches(CGitLaunches &&_Other) = default;

		DMibResultEndsBeforeObject TCUnsafeFuture<CAsyncDestroyAwaiter> f_Init();

		void f_CheckInit() const;
		void f_SetNumRepos(umint _nRepos, bool _bReport = true);
		void f_SetProgressDelay(fp64 _Delay);
		void f_MeasureRepos(TCVector<TCVector<CRepository *>> const &_FilteredRepositories, bool _bReport = true);
		void f_MeasureRepos(TCVector<TCMap<CStr, CReposLocation>> const &_Repositories, bool _bReport = true);

		auto f_Launch
			(
				CRepository const &_Repo
				, TCVector<CStr> const &_Params
				, TCMap<CStr, CStr> const &_Environment
				, CProcessLaunchActor::ESimpleLaunchFlag _Flags
				, CStr const &_Application = "git"
			)
			const
			-> TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult>
		;
		auto f_Launch
			(
				CStr const &_Directory
				, TCVector<CStr> const &_Params
				, TCMap<CStr, CStr> const &_Environment
				, CProcessLaunchActor::ESimpleLaunchFlag _Flags
				, CStr const &_Application = "git"
			)
			const
			-> TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult>
		;
		auto f_Launch
			(
				CRepository _Repo
				, TCVector<CStr> _Params
				, TCFunctionMovable<CStr (CProcessLaunchActor::CSimpleLaunchResult const &_Result)> _fHandleResult
				, CStr _Prefix = {}
				, TCMap<CStr, CStr> _Environment = {}
				, CStr _Application = "git"
			)
			const
			-> TCUnsafeFuture<void>
		;
		TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult> f_OpenRepoEditor(CRepoEditor _Editor, CStr _Repo) const;

		static uint32 fs_MaxProcesses();
		static uint32 fs_GitConcurrency();

		CStr f_GetRepoName(CRepository const &_Repo) const;
		void f_Output(EOutputType _OutputType, CRepository const &_Repo, CStr const &_Output, CStr const &_Prefix = {}) const;
		void f_Output(EOutputType _OutputType, CStr const &_Section, CStr const &_Output) const;
		void f_RepoDone(umint _nDone = 1) const;
		CActorSubscription f_RepoDoneSubscription() const;
		void f_SetOutputOrder(TCVector<TCSet<CStr>> const &_OutputOrder) const;

		TCSharedPointer<CState> m_pState;
		TCSharedPointer<COwner> m_pOwner;

	private:
		TCUnsafeFuture<CProcessLaunchActor::CSimpleLaunchResult> fp_Launch(CProcessLaunchActor::CSimpleLaunch _Launch) const;
	};

	struct CFilteredRepos
	{
		TCVector<TCTuple<CRepository, umint>> f_GetAllRepos() const;

		TCVector<TCMap<CStr, CReposLocation>> m_ReposOrdered;
		TCVector<TCVector<CRepository *>> m_FilteredRepositories;
	};

	struct CBranchSettings
	{
		struct CBranch
		{
			CStr const &f_GetType() const;

			CStr m_Name;
			bool m_bOnlyChanged = true;
		};

		CBranchSettings(CStr const &_OutputDir);

		void f_WriteSettings();
		void f_ReadSettings();
		void f_RemoveBranch(CStr const &_Type);
		void f_SetBranch(CStr const &_Type, CStr const &_Branch, bool _bOnlyChanged);

		TCMap<CStr, CBranch> m_Branches;

		CStr m_OutputDir;
		bool m_bDirty = false;
	};

	struct CLocalFileChange
	{
		CStr m_ChangeType;
		CStr m_File;
	};

	struct CGitBranches
	{
		TCSet<CStr> m_Branches;
		CStr m_Current;
	};

	struct CLogEntry
	{
		CStr m_Hash;
		CStr m_Description;
		bool m_bUnresolved = false;
	};

	struct CLogEntryFull
	{
		CStr m_Commit;
		CStr m_Tree;
		CStr m_Parent;
		CStr m_Author;
		CTime m_AuthorDate;
		CStr m_Committer;
		CTime m_CommitterDate;
		CStr m_FirstLine;
		CStr m_Message;
	};

	struct CGitConfig
	{
		struct CRemote
		{
			CStr m_Url;
			CStr m_TagOptions;
			TCVector<CStr> m_Fetch;
			bool m_bMalterlibLfsSetup = false;
		};

		struct CLfsOptions
		{
			CStr m_Url;
			CStr m_TagOptions;
			TCVector<CStr> m_Fetch;
		};

		struct CLfsCustomTransfer
		{
			CStr m_Arguments;
			CStr m_Path;
			bool m_bConcurrent = false;
		};

		CLfsCustomTransfer m_MalterlibCustomTransfer;
		TCMap<CStr, CRemote> m_Remotes;
		TCMap<CStr, CStr> m_CustomLfsTransferAgents;
		CStr m_UserName;
		CStr m_UserEmail;
		bool m_bWorktreeConfig = false;
	};

	enum EFilterRepoFlag
	{
		EFilterRepoFlag_None               = 0
		, EFilterRepoFlag_OnlyTracked      = DBit(0)
		, EFilterRepoFlag_IncludeNotCloned = DBit(1) // Repositories without a checkout pass filters that don't need one, for listings
	};

	struct CGitVersion
	{
		auto operator <=> (CGitVersion const &_Right) const noexcept = default;

		uint32 m_Major = 0;
		uint32 m_Minor = 0;
		uint32 m_Patch = 0;
	};

	enum class EApplyPolicyFlag
	{
		mc_None            = 0
		, mc_Pretend       = DMibBit(0)
		, mc_CreateMissing = DMibBit(1)
	};

	enum class EGetRepoFlag
	{
		mc_None                    = 0
		, mc_IncludePolicy         = DMibBit(0)
		, mc_IncludeReleasePackage = DMibBit(1)
		, mc_IncludeLicense        = DMibBit(2)
		, mc_IncludeRepoCommit     = DMibBit(3)
	};

	CStr fg_NormalizeLineEndings(CStr const &_Content);
	TCUnsafeFuture<CGitVersion> fg_GetGitVersion(CGitLaunches &_Launches);
	CStr fg_GetGitRoot(CStr const &_Directory);
	CStr fg_GetGitDataDir(CStr const &_GitRoot, CFilePosition const &_Position);
	CStr fg_GetGitCommonDir(CStr const &_DataDir, CFilePosition const &_Position);
	CStr fg_GetGitHeadHash(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo);
	CRepositoryDynamicInfo fg_GetRepositoryDynamicInfo(CRepository const &_Repo);

	CGitConfig fg_GetGitConfig(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, bool _bIsWorktree);
	bool fg_IsSubmodule(CStr const &_DataDir);
	bool fg_IsWorktree(CStr const &_DataDir);
	bool fg_AreGitPathsSame(CStr const &_PathA, CStr const &_PathB);
	TCUnsafeFuture<TCVector<CStr>> fg_ListWorktreePaths(CGitLaunches &_Launches, CStr const &_RepoDir);
	TCUnsafeFuture<CStr> fg_FindSubRepoInWorktrees(CGitLaunches &_Launches, CStr const &_BaseDir, CStr const &_RelativeRepoPath);
	TCUnsafeFuture<void> fg_TransferGitDirMainToWorktree(CGitLaunches &_Launches, CStr const &_MainSubRepoDir, CStr const &_TargetWorktreeSubRepoDir);
	TCUnsafeFuture<void> fg_TransferGitDirWorktreeToMain(CGitLaunches &_Launches, CStr const &_WorktreeSubRepoDir, CStr const &_MainSubRepoDir, CStr const &_WorktreeName);
	TCVector<TCMap<CStr, CReposLocation>> fg_GetRepos(CBuildSystem &_BuildSystem, CBuildSystemData &_Data, EGetRepoFlag _Flags);
	CRepoEditor fg_GetRepoEditor(CBuildSystem &_BuildSystem, CBuildSystemData &_Data);
	TCFuture<bool> fg_IsPerforceRoot(CBuildSystem const &_BuildSystem);
	TCUnsafeFuture<NStorage::TCOptional<CRepository>> fg_GetPerforceRootRepository(CBuildSystem &_BuildSystem, CBuildSystemData &_Data, EGetRepoFlag _Flags);
	void fg_ParseTidySettings(CEJsonSorted const &_Tidy, CRepository &o_Repository);

	TCFunctionMovable<CStr (CProcessLaunchActor::CSimpleLaunchResult const &_Result)> fg_LogAllFunctor();

	auto fg_RepoIsChanged
		(
			CGitLaunches _GitLaunches
			, CRepository _Repo
			, CRepositoryDynamicInfo _DynamicInfo
			, EFilterRepoFlag _Flags
			, bool _bIncludePull
			, CStr _MainRepoBranch
			, CStr _MainRepoDefaultBranch
		)
		-> TCFuture<bool>
	;
	TCFuture<TCVector<CLocalFileChange>> fg_GetLocalFileChanges(CGitLaunches _GitLaunches, CRepository _Repo, bool _bIncludeUntracked);
	TCFuture<CGitBranches> fg_GetBranches(CGitLaunches _GitLaunches, CRepository _Repo, bool _bRemote);
	TCFuture<TCVector<CStr>> fg_GetRemotes(CGitLaunches _GitLaunches, CRepository _Repo);
	TCFuture<bool> fg_FetchCommitByHash(CGitLaunches _GitLaunches, CStr _RepoDir, CStr _Hash, TCMap<CStr, CStr> _Environment);
	TCFuture<CRemotes> fg_GetPushRemotes(CGitLaunches _GitLaunches, CRepository _Repo, TCVector<CStr> _Remotes);
	TCFuture<TCVector<CLogEntry>> fg_GetLogEntries(CGitLaunches _GitLaunches, CRepository _Repo, CStr _From, CStr _To, bool _bReportBadRevision = true);
	TCFuture<TCVector<CLogEntryFull>> fg_GetLogEntriesFull(CGitLaunches _GitLaunches, CRepository _Repo, CStr _From, CStr _To);

	bool fg_BranchExists(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, CStr const &_Branch);
	bool fg_RemoteBranchExists(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, CStr const &_Branch);
	CStr fg_GetBranchHash(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, CStr const &_Branch);
	CStr fg_GetRemoteBranchHash(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, CStr const &_Remote, CStr const &_Branch);
	CStr fg_GetBranch(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo);
	CStr fg_GetRecordedBranch(CStr const &_DataDir);
	void fg_RecordBranch(CStr const &_DataDir, CStr const &_Branch);
	void fg_DetectGitBranchInfo(CStr const &_DataDir, CStr const &_CommonDir, CStr &o_Branch, CStr &o_DefaultBranch);
	CStr fg_GetExpectedBranch(CRepository const &_Repo, CStr const &_MainRepoBranch, CStr const &_MainRepoDefaultBranch);
	CMainRepoBranchInfo fg_GetMainRepoBranchInfo(CStr const &_BaseDir, TCVector<TCMap<CStr, CReposLocation>> const &_ReposOrdered);
	CStr fg_GetBaseBranchFile(CStr const &_BaseDir);
	TCMap<CStr, CStr> fg_ReadBaseBranches(CStr const &_BaseDir);
	bool fg_IsFullCommitHash(CStr const &_Hash);
	CStr fg_UnquoteGitPath(CStr const &_Path);
	CStr fg_EffectiveBaseBranch(CStr const &_BaseBranch, CStr const &_RootDefaultBranch);
	void fg_WriteBaseBranches(CStr const &_BaseDir, TCMap<CStr, CStr> const &_BaseBranches);
	CStr fg_GetComparisonBranch(CStr const &_RepoLocation, CStr const &_Remote, CStr const &_DefaultBranch, CStr const &_BaseBranch);
	CStr fg_RelativeToBase(CStr const &_Path, CStr const &_BaseDir);
	TCFuture<CStr> fg_LaunchBsdTar(TCVector<CStr> _Params, CStr _WorkingDirectory);
	TCFuture<void> fg_LaunchSignCommand(TCVector<CStr> _SignCommand, TCVector<CStr> _Params, CStr _File);
	auto fg_GetRepositoryPinLocation(CRepository const &_Repo, TCMap<CStr, CRepository const *> const &_RepositoryByLocation, CStateHandler &_StateHandler, CStr const &_BaseDir)
		-> CRepositoryPinLocation
	;
	CStr fg_GetRemoteHead(CRepository const &_Repo, CRepositoryDynamicInfo const &_DynamicInfo, CStr const &_Remote);
	CStr fg_HandleRepositoryActionToString(EHandleRepositoryAction _Action, EOutputType &o_OutputType);

	CStr fg_GetHostingProviderClassName(CStr const &_Url);
	bool fg_IsSupportedHostingProvider(CStr const &_Url);

	DMibRunsToCompletion TCFuture<void> fg_UpdateRemotes(CBuildSystem &_BuildSystem, CFilteredRepos const &_FilteredRepositories, CStr const &_ExtraMessage = {});
	TCMap<CStr, CStr> fg_FetchEnvironment(CBuildSystem const &_BuildSystem);

	DMibRunsToCompletion TCUnsafeFuture<void> fg_PrepareSignatureVerification(CBuildSystem &_BuildSystem, TCVector<TCMap<CStr, CReposLocation>> const &_Repos);
	DMibRunsToCompletion TCUnsafeFuture<void> fg_VerifyUpdatedRepository(CBuildSystem &_BuildSystem, CRepository const &_Repo);
	auto fg_GetFilteredRepos
		(
			CBuildSystem::CRepoFilter const &_Filter
			, CBuildSystem &_BuildSystem
			, CBuildSystemData &_Data
			, EGetRepoFlag _GetRepoFlags
			, EFilterRepoFlag _Flags = EFilterRepoFlag_None
		)
		-> TCUnsafeFuture<CFilteredRepos>
	;

	auto fg_ApplyPolicies
		(
			CStr _Url
			, CStr _RepoDir
			, CEJsonSorted _Policy
			, EApplyPolicyFlag _Flags
			, TCFunction<void (EOutputType _OutputType, CStr const &_String)> _fOutputInfo
			, NStorage::TCSharedPointer<NAtomic::TCAtomic<bool>> _pCancelled
		)
		-> TCFuture<void>
	;

	template <typename tf_FOutput>
	void fg_OutputRepositoryInfo(EOutputType _OutputType, CStr const &_Info, EAnsiEncodingFlag _AnsiFlags, CStr const &_RepoName, umint _MaxRepoWidth, tf_FOutput const &_fOutput);
}

#include "Malterlib_BuildSystem_Repository.hpp"
