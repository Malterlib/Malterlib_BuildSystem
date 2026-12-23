// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NBuildSystem
{
	template <typename tf_CContainer, typename tf_FFunctor>
	DMibUnverified DMibRunsToCompletion NConcurrency::TCUnsafeFuture<void> DMibWorkaroundUBSanSectionErrorsDisable fg_ParallelForEach
		(
			DMibKeepsEntries tf_CContainer &&_Container
			, DMibRunsGivenFunctionBeforeCompletion tf_FFunctor &&_fFunctor
			, bool _bSingleThreaded
		)
	;
}

#include "Malterlib_BuildSystem_ParallelForEach.hpp"
