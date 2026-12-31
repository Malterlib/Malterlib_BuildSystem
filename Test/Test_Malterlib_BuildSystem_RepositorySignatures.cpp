// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/BuildSystem/RepositorySignatures>
#include <Mib/Process/ProcessLaunch>
#include <Mib/Test/Exception>
#include <Mib/Test/Test>

namespace
{
	using namespace NMib;
	using namespace NMib::NBuildSystem;
	using namespace NMib::NConcurrency;
	using namespace NMib::NContainer;
	using namespace NMib::NFile;
	using namespace NMib::NProcess;
	using namespace NMib::NStr;
	using namespace NMib::NTest;

	struct CRepositorySignatures_Tests : public CTest
	{
		void f_DoTests();
	};

	void CRepositorySignatures_Tests::f_DoTests()
	{
		DMibTestSuite("Known Unsigned Binaries") -> TCFuture<void>
		{
			auto Capture = co_await (g_CaptureExceptions % "Testing the known unsigned binaries");
			CStr Directory = CFile::fs_GetProgramDirectory() / "KnownUnsignedBinaries";
			if (CFile::fs_FileExists(Directory))
				CFile::fs_DeleteDirectoryRecursive(Directory);
			CFile::fs_CreateDirectory(Directory / "sub");
			fg_TestAddCleanupPath(Directory);
			CProcessLaunch::fs_LaunchTool("git", {"init", "-q", Directory});

			CFile::fs_WriteStringToFile(Directory / "tool", "The tool", false);
			CFile::fs_WriteStringToFile(Directory / "sub/renamed", "The data", false);
			CFile::fs_CreateSymbolicLink("tool", Directory / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);

			CStr Tool = CFile::fs_GetFileChecksum_SHA256(Directory / "tool").f_GetString();
			CStr Data = CFile::fs_GetFileChecksum_SHA256(Directory / "sub/renamed").f_GetString();
			auto Known = CKnownUnsignedBinaries::fs_FromString("file {}\nfile {}\nlink mib -> tool\n"_f << Tool << Data);
			CSignatureVerificationState State{.m_Repository = "Test"};

			{
				DMibTestPath("Known");
				CFile::fs_WriteStringToFile(Directory / State.m_ProposedManifestPath, "For a review", false);
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, Known);
				DMibExpect(Result.m_ManifestError, ==, "");
				DMibExpectTrue(Result.f_Succeeded());
				DMibExpect(Result.m_nVerified, ==, 3u);
			}
			{
				DMibTestPath("Changed File");
				CFile::fs_WriteStringToFile(Directory / "tool", "Another tool", false);
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, Known);
				DMibExpect(Result.m_ManifestError, ==, "No signed manifest. MTool does not recognize these unsigned entries: [tool]");
				CFile::fs_WriteStringToFile(Directory / "tool", "The tool", false);
			}
			{
				DMibTestPath("Changed Link");
				CFile::fs_DeleteFile(Directory / "mib");
				CFile::fs_CreateSymbolicLink("sub/renamed", Directory / "mib", EFileAttrib_File, ESymbolicLinkFlag_Relative);
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, Known);
				DMibExpect(Result.m_ManifestError, ==, "No signed manifest. MTool does not recognize these unsigned entries: [mib]");
				CFile::fs_DeleteFile(Directory / "mib");
			}
#ifndef DPlatformFamily_Windows
			{
				DMibTestPath("Backslash in Name");
				CStr Other = CFile::fs_GetProgramDirectory() / "KnownUnsignedBinariesBackslash";
				CProcessLaunch::fs_LaunchTool("sh", {"-c", "rm -rf \"$0\"", Other}); // CFile treats backslashes in names as path separators.
				CProcessLaunch::fs_LaunchTool("git", {"init", "-q", Other});
				CFile::fs_WriteStringToFile(Other / ".git/info/exclude", "ignored*\n", false);
				CProcessLaunch::fs_LaunchTool("sh", {"-c", "cd \"$0\"; cp ../KnownUnsignedBinaries/tool tool; cp tool 'ignored\\file'", Other});
				auto Ignored = co_await fg_VerifyRepositorySignatures(Other, State, {}, Known);
				DMibExpect(Ignored.m_ManifestError, ==, "");

				CProcessLaunch::fs_LaunchTool("sh", {"-c", "cd \"$0\"; cp tool 'sub\\tool'; mkdir 'a\\directory'; cp tool 'a\\directory/tool'", Other});
				auto Result = co_await fg_VerifyRepositorySignatures(Other, State, {}, Known);
				DMibExpect(Result.m_ManifestError.f_Find("Cannot verify paths containing backslashes"), >=, 0);
				DMibExpect(Result.m_UnusableFiles.f_GetLen(), ==, 2u);
				DMibExpect(fg_QuarantineUnverifiedFiles(Other, Other / ".git", Result).m_nMoved, ==, 3u);
				DMibExpect(CProcessLaunch::fs_LaunchTool("sh", {"-c", "ls \"$0\"", Other}).f_Trim(), ==, "ignored\\file");
				CProcessLaunch::fs_LaunchTool("sh", {"-c", "rm -rf \"$0\"", Other});
			}
#endif
			{
				DMibTestPath("Quoted Ignored File");
				CFile::fs_WriteStringToFile(Directory / ".git/info/exclude", "ignored*\n", false);
				CFile::fs_WriteStringToFile(Directory / "ignored \xC3\xA5", "Not from Git", false);
#ifndef DPlatformFamily_Windows
				CFile::fs_WriteStringToFile(Directory / "ignored \"\t", "Not from Git", false);
#endif
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, Known);
				DMibExpect(Result.m_ManifestError.f_Find("ignored"), <, 0);
			}
			{
				DMibTestPath("No List");
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, {}).f_Wrap();
				DMibExpect(Result.f_GetExceptionStr().f_Find("MTool has no list of known unsigned binaries"), >=, 0);
			}
			{
				DMibTestPath("No Roots");
				CFile::fs_WriteStringToFile(Directory / State.m_ManifestPath, "{}", false);
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, {}, Known).f_Wrap();
				DMibExpect(Result.f_GetExceptionStr().f_Find("Both classical and post-quantum signing roots are required"), >=, 0);
			}
			{
				DMibTestPath("Unusable Manifest");
				CFile::fs_WriteStringToFile(Directory / State.m_ManifestPath, "{}", false);
				CTrustedRoots Roots;
				Roots.m_Release.f_Insert();
				Roots.m_PostQuantum.f_Insert();
				Roots.m_Timestamp.f_Insert();
				auto Result = co_await fg_VerifyRepositorySignatures(Directory, State, Roots, Known);
				DMibExpect(Result.m_ManifestError, ==, "Both '.manifest.json' and '.manifest.json.signature.json' must exist as regular files");

				auto Quarantined = fg_QuarantineUnverifiedFiles(Directory, Directory / ".git", Result);
				CStr Quarantine = Quarantined.m_Directory;
				DMibExpect(Quarantined.m_nMoved, ==, 4u);
				DMibExpect(Quarantined.m_Deleted, ==, TCVector<CStr>());
				DMibExpectTrue(Quarantine.f_StartsWith(Directory / ".git/malterlib/quarantine/"));
				DMibExpect(CFile::fs_ReadStringFromFile(Quarantine / "sub/renamed", true), ==, "The data");
				DMibExpectFalse(CFile::fs_FileExists(Directory / "tool"));
				DMibExpectFalse(CFile::fs_FileExists(Directory / "sub/renamed"));
			}

			DMibExpectException(CKnownUnsignedBinaries::fs_FromString("file 1234\n"), DMibErrorInstance("Invalid entry 'file 1234' in the list of known unsigned binaries"));

			co_return {};
		};
	}

	DMibTestRegister(CRepositorySignatures_Tests, Malterlib::BuildSystem);
}
