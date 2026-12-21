// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/BuildSystem/BuildSystem>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/Actor/Timer>
#include <Mib/Test/Exception>

namespace
{
	using namespace NMib;
	using namespace NMib::NBuildSystem;
	using namespace NMib::NConcurrency;
	using namespace NMib::NContainer;
	using namespace NMib::NStorage;
	using namespace NMib::NStr;

	struct CCounts
	{
		NAtomic::TCAtomic<umint> m_nStarted = 0;
		NAtomic::TCAtomic<umint> m_nFinished = 0;
	};

	TCFuture<void> fg_Work(TCSharedPointer<CCounts> _pCounts)
	{
		co_await fg_Timeout(0.005);
		++_pCounts->m_nFinished;

		co_return {};
	}

	DMibRunsToCompletionEntry TCFuture<void> fg_RunForEach(TCSharedPointer<CCounts> _pCounts, umint _nValues, umint _iThrow, bool _bSingleThreaded)
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;
		co_await fg_ContinueRunningOnActor(fg_ConcurrentActor());

		TCVector<umint> Values;
		for (umint iValue = 0; iValue < _nValues; ++iValue)
			Values.f_Insert(iValue);

		co_await fg_ParallelForEach
			(
				Values
				, [_pCounts, _iThrow](umint _iValue) -> TCFuture<void>
				{
					if (_iValue == _iThrow)
						DMibError("Start failed");

					++_pCounts->m_nStarted;

					return fg_Work(_pCounts);
				}
				, _bSingleThreaded
			)
		;

		co_return {};
	}

	struct CBuildSystemParallelForEach_Tests : public NTest::CTest
	{
		void f_DoTests();
	};

	void CBuildSystemParallelForEach_Tests::f_DoTests()
	{
		DMibTestSuite("JoinsWhenStartingThrows") -> TCFuture<void>
		{
			// The parallel mode calls the functor itself for the first of every nConcurrency values, and in a dispatched closure for the others
			umint nConcurrency = fg_ConcurrencyManager().f_GetConcurrency();
			umint nValues = fg_Max(nConcurrency * 2, umint(64));

			for (bool bSingleThreaded : {false, true})
			{
				DMibTestPath(bSingleThreaded ? "SingleThreaded" : "Parallel");

				for (umint iThrow : TCSet<umint>{0, 17, nConcurrency, nValues - 1})
				{
					DMibTestPath("{}"_f << iThrow);

#ifdef DMibSanitizerEnabled_UndefinedBehavior
					// With UBSan on Linux an exception that the functor throws in a dispatched closure isn't caught and ends the process
					if (!bSingleThreaded && iThrow % nConcurrency != 0)
						continue;
#endif
					TCSharedPointer<CCounts> pCounts = fg_Construct();
					auto Result = co_await fg_RunForEach(pCounts, nValues, iThrow, bSingleThreaded).f_Wrap();

					DMibExpectFalse(Result);
					DMibExpect(Result.f_GetExceptionStr(), ==, "Start failed");
					DMibExpect(pCounts->m_nFinished.f_Load(), ==, pCounts->m_nStarted.f_Load());
				}
			}

			co_return {};
		};
	}

	DMibTestRegister(CBuildSystemParallelForEach_Tests, Malterlib::BuildSystem);
}
