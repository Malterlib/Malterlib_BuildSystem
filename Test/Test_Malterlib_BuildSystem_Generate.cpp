// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/BuildSystem/BuildSystem>
#include <Mib/Concurrency/DistributedActorTestHelpers>
#include <Mib/File/ExeFS>
#include <Mib/File/VirtualFSs/MalterlibFS>
#include <Mib/Test/Exception>

namespace
{
	using namespace NMib;
	using namespace NMib::NEncoding;
	using namespace NMib::NStr;
	using namespace NMib::NFile;
	using namespace NMib::NContainer;
	using namespace NMib::NBuildSystem;
	using namespace NMib::NStorage;
	using namespace NMib::NConcurrency;

	struct CCommandLineControlActorTest : public ICCommandLineControl
	{
		TCFuture<TCActorSubscriptionWithID<>> f_RegisterForStdInBinary(FOnBinaryInput _fOnInput, NProcess::EStdInReaderFlag _Flags) override;
		TCFuture<TCActorSubscriptionWithID<>> f_RegisterForStdIn(FOnInput _fOnInput, NProcess::EStdInReaderFlag _Flags) override;
		TCFuture<TCActorSubscriptionWithID<>> f_RegisterForCancellation(FOnCancel _fOnCancel) override;
		TCFuture<TCActorSubscriptionWithID<>> f_RegisterForScreenChange(FOnScreenChange _fOnScreenChange) override;
		TCFuture<NContainer::CIOByteVector> f_ReadBinary() override;
		TCFuture<NStr::CStrIO> f_ReadLine() override;
		TCFuture<NStr::CStrIO> f_ReadPrompt(NProcess::CStdInReaderPromptParams _Params) override;
		TCFuture<void> f_AbortReads() override;
		TCFuture<void> f_StdOut(NStr::CStrIO _Output) override;
		TCFuture<void> f_StdOutBinary(NContainer::CIOByteVector _Output) override;
		TCFuture<void> f_StdErr(NStr::CStrIO _Output) override;
		TCFuture<void> f_StdErrBinary(NContainer::CIOByteVector _Output) override;
		void f_Clear();
		TCFuture<CU2FRegister::CResult> f_U2F_Register(CU2FRegister _Register) override;
		TCFuture<CU2FAuthenticate::CResult> f_U2F_Authenticate(CU2FAuthenticate _Authenticate) override;
		TCFuture<void> f_Clipboard_SetText(NStr::CStrIO _Text) override;
		TCFuture<NStr::CStrIO> f_Clipboard_GetText() override;
		TCFuture<NEncoding::CEJsonSorted> f_Request(NEncoding::CEJsonSorted _Request) override;

	private:
		TCFuture<void> fp_Destroy() override;
	};

	TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActorTest::f_RegisterForStdInBinary(FOnBinaryInput _fOnInput, NProcess::EStdInReaderFlag _Flags)
	{
		co_return {};
	}

	TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActorTest::f_RegisterForStdIn(FOnInput _fOnInput, NProcess::EStdInReaderFlag _Flags)
	{
		co_return {};
	}

	TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActorTest::f_RegisterForCancellation(FOnCancel _fOnCancel)
	{
		co_return {};
	}

	TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActorTest::f_RegisterForScreenChange(FOnScreenChange _fOnScreenChange)
	{
		co_return {};
	}

	TCFuture<NContainer::CIOByteVector> CCommandLineControlActorTest::f_ReadBinary()
	{
		co_return {};
	}

	TCFuture<NStr::CStrIO> CCommandLineControlActorTest::f_ReadLine()
	{
		co_return {};
	}

	TCFuture<NStr::CStrIO> CCommandLineControlActorTest::f_ReadPrompt(NProcess::CStdInReaderPromptParams _Params)
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_AbortReads()
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_StdOut(NStr::CStrIO _Output)
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_StdOutBinary(NContainer::CIOByteVector _Output)
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_StdErr(NStr::CStrIO _Output)
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_StdErrBinary(NContainer::CIOByteVector _Output)
	{
		co_return {};
	}

	void CCommandLineControlActorTest::f_Clear()
	{
	}

	TCFuture<ICCommandLineControl::CU2FRegister::CResult> CCommandLineControlActorTest::f_U2F_Register(CU2FRegister _Register)
	{
		co_return {};
	}

	TCFuture<ICCommandLineControl::CU2FAuthenticate::CResult> CCommandLineControlActorTest::f_U2F_Authenticate(CU2FAuthenticate _Authenticate)
	{
		co_return {};
	}

	TCFuture<void> CCommandLineControlActorTest::f_Clipboard_SetText(NStr::CStrIO _Text)
	{
		DMibNeverGetHere;
		co_return {};
	}

	TCFuture<NStr::CStrIO> CCommandLineControlActorTest::f_Clipboard_GetText()
	{
		DMibNeverGetHere;
		co_return {};
	}

	TCFuture<NEncoding::CEJsonSorted> CCommandLineControlActorTest::f_Request(NEncoding::CEJsonSorted _Request)
	{
		co_return DMibErrorInstance("The test command line does not handle requests");
	}

	TCFuture<void> CCommandLineControlActorTest::fp_Destroy()
	{
		co_return {};
	}

	struct CGenerate_Tests : public NMib::NTest::CTest
	{
		void f_DoTests();

	private:
		struct CTestGenerate
		{
			CStr m_OutputDirectory;
			CStr m_SourceDirectory;
			CStr m_ExpectedContents;
			CEJsonSorted m_BuildSystemData;
		};

		CEJsonSorted fp_Generate(CStr const &_TestName, TCOptional<TCMap<CStr, CStr>> const &_Environment, bool _bFresh = true, bool *o_pChanged = nullptr);

		CTestGenerate fp_TestGenerate(CStr const &_TestName, TCOptional<TCMap<CStr, CStr>> const &_Environment = {});

		CParseLocation fp_GetLocationInFile(CStr const &_FileName, CStr const &_String);
	};

	void CGenerate_Tests::f_DoTests()
	{
		DMibTestSuite("Empty")
		{
			fp_TestGenerate("Empty");
		};
		DMibTestSuite("Simple")
		{
			fp_TestGenerate("Simple");
		};
		DMibTestSuite("Expand")
		{
			fp_TestGenerate("Expand");
		};
		DMibTestSuite("ReplacedExpandedGroup")
		{
			fp_TestGenerate("ReplacedExpandedGroup");
		};
		DMibTestSuite("GenerateFile")
		{
			auto TestGenerate = fp_TestGenerate("GenerateFile");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, "Generate File Contents");
		};
		DMibTestSuite("Types")
		{
			auto TestGenerate = fp_TestGenerate("Types");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			auto ExpectedContents = CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt");
			DMibExpect(ExpectedContents, ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("Append")
		{
			auto TestGenerate = fp_TestGenerate("Append");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile1.txt"));
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile2.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile1.txt"), ==, TestGenerate.m_ExpectedContents);
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile2.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FunctionCallAppend")
		{
			auto TestGenerate = fp_TestGenerate("FunctionCallAppend");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("Accessors")
		{
			auto TestGenerate = fp_TestGenerate("Accessors");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("DynamicValue")
		{
			auto TestGenerate = fp_TestGenerate("DynamicValue");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FunctionCall")
		{
			auto TestGenerate = fp_TestGenerate("FunctionCall");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FunctionDefaulted")
		{
			auto TestGenerate = fp_TestGenerate("FunctionDefaulted");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FunctionCallAsVariable")
		{
			CStr TempDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests/FunctionCallAsVariable";
			CStr BuildSystemFile = TempDirectory / "Test.MBuildSystem";
			TCVector<CParseError> ExpectedParseErrors =
				{
					{"error: Trying to access a function as a variable, you need to call it", {BuildSystemFile, 1, 44, 13}, 0}
					, {"Contributing values", {}, 1, true}
					, {"Contributing to value", {BuildSystemFile, 1, 44, 13}, 2}
					, {"Context contributing values", {}, 1, true}
					,
					{
						"Property.CalcValue\n"
						"    {\n"
						"        \"Test\": undefined,\n"
						"        \"TestOptional\": {\n"
						"            \"InnerValue\": \"Default\"\n"
						"        },\n"
						"        \"TestOptional.InnerValue\": \"Not inner\"\n"
						"    }"
						, {BuildSystemFile, 1, 44, 13}
						, 2
					}
					,
					{
						"Property.GetDefaulted\n"
						"    \"Default\""
						, {BuildSystemFile, 1, 35, 16}
						, 2
					}
					,
					{
						"Condition\n"
						"    true"
						, {BuildSystemFile, 1, 37, 13}
						, 2
					}
					, {"Other messages", {}, 1, true}
					, {"See definition of function type", {BuildSystemFile, 1, 26, 13}, 2}
					, {"Other message contributing values", {}, 2, true}
					, {"Type", {BuildSystemFile, 1, 26, 13}, 3}
					, {"Parent contexts", {}, 1, true}
					, {"Context", {BuildSystemFile, 1, 60, 12}, 2}
					, {"Parent context contributing values", {}, 2, true}
					,
					{
						"Call builtin 'ToString'"
						, fp_GetLocationInFile("Malterlib_BuildSystem_Evaluate_BuiltinFunctions_String.cpp", "DMibBuildSystemFilePosition // ToString")
						, 3
					}
					, {"Entity and parents", {}, 2, true}
					, {"Path=Root->GenerateFile:TestFile", {BuildSystemFile, 1, 18, 15}, 3}
				}
			;

			DMibExpectException(fp_TestGenerate("FunctionCallAsVariable"), DMibExceptionInstanceParse(CParseError::fs_ToString(ExpectedParseErrors), {}));
		};
		DMibTestSuite("ForEach")
		{
			auto TestGenerate = fp_TestGenerate("ForEach");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("ForEachRecursive")
		{
			auto TestGenerate = fp_TestGenerate("ForEachRecursive");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		// Recursive wildcard groups preserve leading and trailing spaces in directory names.
		DMibTestSuite("RecursiveGroups")
		{
			CStr SourceDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests/RecursiveGroups";
			fg_TestAddCleanupPath(SourceDirectory);
			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput/RecursiveGroups");

			fp_Generate("RecursiveGroups", {});
			CFile::fs_CreateDirectory(SourceDirectory / "Sources/ Leading");
			CFile::fs_WriteStringToFile(SourceDirectory / "Sources/ Leading/Inner.cpp", "", false);
#ifndef DPlatformFamily_Windows
			CFile::fs_CreateDirectory(SourceDirectory / "Sources/ Leading/Trailing ");
			CFile::fs_WriteStringToFile(SourceDirectory / "Sources/ Leading/Trailing /Deep.cpp", "", false);
#endif

			auto BuildSystemData = fp_Generate("RecursiveGroups", {}, false);
			auto &Target = BuildSystemData["Workspaces"]["TestWorkspace"]["Targets"]["TestTarget"];

			auto fGroupFiles = [&](CStr const &_Group) -> TCVector<CStr>
				{
					TCVector<CStr> Files;
					if (auto *pFiles = Target["Files"].f_GetMember(_Group))
					{
						for (auto &File : pFiles->f_Object())
							Files.f_Insert(File.f_Name());
					}
					return Files;
				}
			;

			DMibExpect(fGroupFiles("Plain"), ==, TCVector<CStr>{SourceDirectory / "Sources/Plain/File.cpp"});
			DMibExpect(fGroupFiles(" Leading"), ==, TCVector<CStr>{SourceDirectory / "Sources/ Leading/Inner.cpp"});
			DMibExpect(fGroupFiles("Leading"), ==, TCVector<CStr>{});
#ifndef DPlatformFamily_Windows
			DMibExpect(fGroupFiles(" Leading/Trailing "), ==, TCVector<CStr>{SourceDirectory / "Sources/ Leading/Trailing /Deep.cpp"});
#endif
		};
		// Both executables inherit same-named groups from different libraries.
		DMibTestSuite("IndirectDependencyGroups")
		{
			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTests/IndirectDependencyGroups");
			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput/IndirectDependencyGroups");

			auto BuildSystemData = fp_Generate("IndirectDependencyGroups", {});
			auto &Targets = BuildSystemData["Workspaces"]["TestWorkspace"]["Targets"];

			TCVector<CStr> ExpectedDependencies = {"Lib_Base", "Lib_Init", "Lib_Leaf1", "Lib_Leaf2", "Lib_Shared", "Lib_Sub1", "Lib_Sub2"};
			for (CStr TargetName : {"Exe_Client", "Exe_Server"})
			{
				DMibTestPath(TargetName);

				TCVector<CStr> Dependencies;
				if (auto *pDependencies = Targets[TargetName].f_GetMember("Dependencies"))
				{
					for (auto &Dependency : pDependencies->f_Object())
						Dependencies.f_Insert(Dependency.f_Name());
				}

				DMibExpect(Dependencies, ==, ExpectedDependencies);
			}
		};
		// The injected file must survive rebuilding the dependency groups.
		DMibTestSuite("InjectedDependencyGroups")
		{
			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTests/InjectedDependencyGroups");
			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput/InjectedDependencyGroups");

			auto BuildSystemData = fp_Generate("InjectedDependencyGroups", {});
			auto &Target = BuildSystemData["Workspaces"]["TestWorkspace"]["Targets"]["Exe_App"];

			TCVector<CStr> Files;
			if (auto *pFiles = Target["Files"].f_GetMember("Support/Startup"))
			{
				for (auto &File : pFiles->f_Object())
					Files.f_Insert(CFile::fs_GetFile(File.f_Name()));
			}

			DMibExpect(Files, ==, TCVector<CStr>{"Startup.cpp"});
		};
		DMibTestSuite("Ternary")
		{
			auto TestGenerate = fp_TestGenerate("Ternary");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("DynamicDefault")
		{
			auto TestGenerate = fp_TestGenerate("DynamicDefault");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FunctionCallWithCondition")
		{
			CStr TempDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests/FunctionCallWithCondition";
			CStr BuildSystemFile = TempDirectory / "Test.MBuildSystem";
			TCVector<CParseError> ExpectedParseErrors =
				{
					{"error: No such function: Property.TestFunction", {BuildSystemFile, 1, 32, 12}, 0}
					, {"Contributing values", {}, 1, true}
					, {"Contributing to value", {BuildSystemFile, 1, 32, 12}, 2}
					, {"Context contributing values", {}, 1, true}
					,
					{
						"Condition\n"
						"    false"
						, {BuildSystemFile, 1, 26, 11}
						, 2
					}
					,
					{
						"Apply default\n"
						"    false"
						, {BuildSystemFile, 1, 22, 7}
						, 2
					}
				}
			;

			DMibExpectException(fp_TestGenerate("FunctionCallWithCondition"), DMibExceptionInstanceParse(CParseError::fs_ToString(ExpectedParseErrors), {}));
		};

		DMibTestSuite("QuotedConfiguration")
		{
			CStr BuildSystemFile = CFile::fs_GetProgramDirectory() / "BuildSystemTests/QuotedConfiguration/Test.MBuildSystem";
			TCVector<CParseError> ExpectedParseErrors =
				{
					{"error: The name of a Configuration can't contain a double quote", {BuildSystemFile, 0, 5, 15}, 0}
				}
			;

			DMibExpectException(fp_TestGenerate("QuotedConfiguration"), DMibExceptionInstanceParse(CParseError::fs_ToString(ExpectedParseErrors), {}));
		};

		DMibTestSuite("TypeWithCondition")
		{
			CStr TempDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests/TypeWithCondition";
			CStr BuildSystemFile = TempDirectory / "Test.MBuildSystem";
			CStr BuildSystemSourceDir = CFile::fs_GetExpandedPath(CStr(DMibPFile) + "/../../Source") + "/";
#ifdef DPlatformFamily_Windows
			BuildSystemSourceDir = BuildSystemSourceDir.f_ReplaceChar('/', '\\');
#endif
			TCVector<CParseError> ExpectedParseErrors =
				{
					{"error: Could not find user type of name 'CTest'", {BuildSystemFile, 1, 40, 12}, 0}
					, {"Contributing values", {}, 1, true}
					, {"Contributing to value", {BuildSystemFile, 1, 40, 12}, 2}
					, {"Context contributing values", {}, 1, true}
					,
					{
						"Apply default\n"
						"    {\n"
						"        \"Test\": \"Test\"\n"
						"    }"
						, {BuildSystemFile, 1, 35, 16}
						, 2
					}
					,
					{
						"Condition\n"
						"    false"
						, {BuildSystemFile, 1, 25, 15}
						, 2
					}
					,
					{
						"Initial value: Property.Platform\n"
						"    \"TestPlatform\""
						, fp_GetLocationInFile("Malterlib_BuildSystem.cpp", "DMibBuildSystemFilePosition, \"Initial value")
						, 2
					}
					, {"Parent contexts", {}, 1, true}
					, {"Context", {BuildSystemFile, 1, 40, 12}, 2}
					, {"Entity and parents", {}, 2, true}
					, {"Path=Root->GenerateFile:TestFile", {BuildSystemFile, 1, 29, 15}, 3}
				}
			;

			DMibExpectException(fp_TestGenerate("TypeWithCondition"), DMibExceptionInstanceParse(CParseError::fs_ToString(ExpectedParseErrors), {}));
		};

		DMibTestSuite("Environment")
		{
			TCMap<CStr, CStr> Environment =
				{
					{"TestString", "String1"}
					, {"TestBoolTRUE", "TRUE"}
					, {"TestBoolFALSE", "FALSE"}
					, {"TestBool1", "1"}
					, {"TestBool0", "0"}
					, {"TestBool_true", "true"}
					, {"TestBool_false", "false"}
					, {"TestInt0", "0"}
					, {"TestInt50", "50"}
					, {"TestIntNeg50", "-50"}
					, {"TestFloat0", "0.0"}
					, {"TestFloat55_5", "55.5"}
					, {"TestFloatNeg55_5", "-55.5"}
					, {"TestFloatInf", "Inf"}
					, {"TestDate", "2020-03-22 11:11"}
					, {"TestBinary", "VGVzdEJhc2U2NAo="}
					, {"TestArrayString", "Test1;Test2;Test3"}
					, {"TestArrayInt", "1;2;3"}
					, {"TestObject", "TestString=Test;TestInt=5;TestArrayString=[\"Test\"];TestArrayInt=[5]"}
					, {"TestOneOf", "5"}
				}
			;
			auto TestGenerate = fp_TestGenerate("Environment", Environment);

			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("EnvironmentChanged")
		{
			CStr TestName = "EnvironmentChanged";
			CStr OutputDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput" / TestName;

			fg_TestAddCleanupPath(CFile::fs_GetProgramDirectory() / "BuildSystemTests" / TestName);
			fg_TestAddCleanupPath(OutputDirectory);

			TCMap<CStr, CStr> ShelfEnvironment = {{"TestBaseChangeList", "168000"}, {"TestChangeList", "168630"}};
			TCMap<CStr, CStr> OtherShelfEnvironment = {{"TestBaseChangeList", "168000"}, {"TestChangeList", "168700"}};

			// Regeneration must be detected both when a variable becomes set and when a set variable changes or is removed
			auto fCheckGenerate = [&](CStr const &_Case, TCMap<CStr, CStr> const &_Environment, bool _bFresh, bool _bExpectChanged, CStr const &_ExpectedContents)
				{
					DMibTestPath(_Case);

					bool bChanged = false;
					fp_Generate(TestName, _Environment, _bFresh, &bChanged);

					DMibExpect(bChanged, ==, _bExpectChanged);
					DMibExpect(CFile::fs_ReadStringFromFile(OutputDirectory / "TestGenerateFile.txt"), ==, _ExpectedContents);
				}
			;

			fCheckGenerate("Unset", {}, true, true, "Value");
			fCheckGenerate("UnsetUnchanged", {}, false, false, "Value");
			fCheckGenerate("Set", ShelfEnvironment, false, true, "Value - 168630");
			fCheckGenerate("SetUnchanged", ShelfEnvironment, false, false, "Value - 168630");
			fCheckGenerate("SetChanged", OtherShelfEnvironment, false, true, "Value - 168700");
			fCheckGenerate("Removed", {}, false, true, "Value");
		};
		DMibTestSuite("DynamicString")
		{
			auto TestGenerate = fp_TestGenerate("DynamicString");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("Import")
		{
			auto TestGenerate = fp_TestGenerate("Import");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("DefaultedTypes")
		{
			auto TestGenerate = fp_TestGenerate("DefaultedTypes");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("BinaryOperators")
		{
			auto TestGenerate = fp_TestGenerate("BinaryOperators");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("PrefixLogicalNotBinaryPrecedence")
		{
			auto TestGenerate = fp_TestGenerate("PrefixLogicalNotBinaryPrecedence");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("LineBreakContinuation")
		{
			auto TestGenerate = fp_TestGenerate("LineBreakContinuation");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("FormatString")
		{
			auto TestGenerate = fp_TestGenerate("FormatString");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("Namespace")
		{
			auto TestGenerate = fp_TestGenerate("Namespace");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
		DMibTestSuite("SwitchLazy")
		{
			auto TestGenerate = fp_TestGenerate("SwitchLazy");
			DMibAssertTrue(CFile::fs_FileExists(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"));
			DMibExpect(CFile::fs_ReadStringFromFile(TestGenerate.m_OutputDirectory / "TestGenerateFile.txt"), ==, TestGenerate.m_ExpectedContents);
		};
	}

	// A non-fresh generate reuses the previous output and source files so dependency checks see only the changes made by the test
	CEJsonSorted CGenerate_Tests::fp_Generate(CStr const &_TestName, TCOptional<TCMap<CStr, CStr>> const &_Environment, bool _bFresh, bool *o_pChanged)
	{
		CStr TempDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests" / _TestName;
		CStr OutputDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput" / _TestName;

		if (_bFresh)
		{
			CExeFS SourceFS;
			if (!fg_OpenExeFS(SourceFS))
				DMibError("Could not open ExeFS");

			CFileSystemInterface_VirtualFS SourceVirtualFS(SourceFS.m_FileSystem);
			CFileSystemInterface_Disk DestinationFS;

			if (CFile::fs_FileExists(OutputDirectory))
				CFile::fs_DeleteDirectoryRecursive(OutputDirectory);

			CFile::fs_CreateDirectory(OutputDirectory);

			CFile::fs_CreateDirectory(TempDirectory);

			[[maybe_unused]] auto Files = SourceVirtualFS.f_FindFiles("*", EFileAttrib_File | EFileAttrib_Directory, true);

			SourceVirtualFS.f_CopyFiles(CStr("TestFiles") / _TestName / "*", DestinationFS, TempDirectory);
		}

		CGenerateOptions GenerateOptions;
		auto &GenerateSettings = GenerateOptions.m_Settings;
		GenerateSettings.m_SourceFile = TempDirectory / "Test.MBuildSystem";
		GenerateSettings.m_OutputDir = OutputDirectory;
		GenerateSettings.m_Generator = "Test";
		if (_Environment)
			GenerateSettings.m_Environment = *_Environment;

		GenerateSettings.m_GenerationFlags |= EGenerationFlag_AbsoluteFilePaths | EGenerationFlag_SingleThreaded | EGenerationFlag_DisableUserSettings;

		GenerateOptions.m_DetailedPositions = EDetailedPositions_Enable;
		GenerateOptions.m_bDetailedValues = true;

		bool bChanged = false;
		CBuildSystem::ERetry Retry;

		{
			CActorRunLoopTestHelper RunLoopHelper;

			TCDistributedActor<CCommandLineControlActorTest> CommandLineControlActor = fg_Construct();
			TCSharedPointer<CCommandLineControl> pCommandLineControl = fg_Construct();
			pCommandLineControl->m_ControlActor = CommandLineControlActor->f_ShareInterface<ICCommandLineControl>();

			(
				g_Dispatch / [&]() -> TCUnsafeFuture<void>
				{
					co_await ECoroutineFlag_CaptureMalterlibExceptions;

					Retry = co_await CBuildSystem::fs_RunBuildSystem
						(
							[&](NBuildSystem::CBuildSystem *_pBuildSystem) -> TCUnsafeFuture<CBuildSystem::ERetry>
							{
								co_await ECoroutineFlag_CaptureMalterlibExceptions;

								CBuildSystem::ERetry Retry = CBuildSystem::ERetry_None;
								if (co_await _pBuildSystem->f_Action_Generate(GenerateOptions, Retry))
									bChanged = true;
								co_return Retry;
							}
							, pCommandLineControl
							, [](CStr const &_Output, bool _bError)
							{
							}
							, GenerateOptions
						)
					;

					co_return {};
				}
			)
			.f_CallSync(RunLoopHelper.m_pRunLoop);
		}

		DMibExpect(Retry, ==, CBuildSystem::ERetry_None)(ETestFlag_Aggregated);

		if (o_pChanged)
			*o_pChanged = bChanged;

		auto GeneratorFile = OutputDirectory / "BuildSystemData.json";

		return CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(GeneratorFile), GeneratorFile);
	}

	CGenerate_Tests::CTestGenerate CGenerate_Tests::fp_TestGenerate(CStr const &_TestName, TCOptional<TCMap<CStr, CStr>> const &_Environment)
	{
		CTestGenerate TestGenerate;
		TestGenerate.m_SourceDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTests" / _TestName;
		TestGenerate.m_OutputDirectory = CFile::fs_GetProgramDirectory() / "BuildSystemTestsOutput" / _TestName;

		fg_TestAddCleanupPath(TestGenerate.m_SourceDirectory);
		fg_TestAddCleanupPath(TestGenerate.m_OutputDirectory);

		auto BuildSystemData = fp_Generate(_TestName, _Environment);
		CStr BuildSystemDataFile = TestGenerate.m_SourceDirectory / "ExpectedBuildSystemData.json";

		CStr StringContents = CFile::fs_ReadStringFromFile(BuildSystemDataFile, true);
		StringContents = StringContents.f_Replace(("/Deploy/Tests/BuildSystemTests/{}/"_f << _TestName).f_GetStr(), ("{}/"_f << TestGenerate.m_SourceDirectory).f_GetStr());
		StringContents = StringContents.f_Replace(("/Deploy/Tests/BuildSystemTestsOutput/{}/"_f << _TestName).f_GetStr(), ("{}/"_f << TestGenerate.m_OutputDirectory).f_GetStr());

		CEJsonSorted ExpectedBuildSystemData = CEJsonSorted::fs_FromString(StringContents, BuildSystemDataFile);
		DMibAssert(BuildSystemData, ==, ExpectedBuildSystemData)(ETestFlag_Aggregated);
		TestGenerate.m_BuildSystemData = fg_Move(ExpectedBuildSystemData);
		CStr ExpectedContentsFile = TestGenerate.m_SourceDirectory / "ExpectedContents.txt";

		if (CFile::fs_FileExists(ExpectedContentsFile))
			TestGenerate.m_ExpectedContents = CFile::fs_ReadStringFromFile(ExpectedContentsFile, true);

		return TestGenerate;
	}

	CParseLocation CGenerate_Tests::fp_GetLocationInFile(CStr const &_FileName, CStr const &_String)
	{
		CExeFS SourceFS;
		if (!fg_OpenExeFS(SourceFS))
			DMibError("Could not open ExeFS");

		CStr BuildSystemSourceDir = CFile::fs_GetExpandedPath(CStr(DMibPFile) + "/../../Source");
#ifdef DPlatformFamily_Windows
		BuildSystemSourceDir = BuildSystemSourceDir.f_ReplaceChar('\\', '/');
#endif

		CFileSystemInterface_VirtualFS SourceVirtualFS(SourceFS.m_FileSystem);

		auto FileContents = SourceVirtualFS.f_ReadStringFromFile(CStr("Source") / _FileName, true);
		uint32 iLine = 0;
		for (auto &Line : FileContents.f_SplitLine())
		{
			++iLine;
			if (auto iFound = Line.f_Find(_String); iFound >= 0)
				return CParseLocation{BuildSystemSourceDir / _FileName, 0, iLine, 0};
		}

		DMibError("String '{}' not found in file '{}'"_f << _String << _FileName);
	}
}

DMibTestRegister(CGenerate_Tests, Malterlib::BuildSystem);
