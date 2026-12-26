// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NBuildSystem
{
	struct CPropertyKeyReference;
	struct CStringAndHash;

	struct CStringCache
	{
		void f_AddConstantString(CStringAndHash const &_String);
		void f_AddConstantString(CPropertyKeyReference const &_Key);
		void f_AddConstantStringWithoutHash(NStr::CStr const &_String);

		NStr::CStr const &f_AddString(NStr::CStr const &_String, uint32 _Hash);

		NThread::CMutualManyRead m_Lock;
		NContainer::TCMap<uint32, NStr::CStr> m_Strings;

	private:
		void fp_AddConstantString(NStr::CStr const &_String, uint32 _Hash);
	};

	struct CAssertAddedToStringCache
	{
	};

	struct CStringAndHash
	{
		CStringAndHash(CStringCache &o_StringCache, NStr::CStr const &_String, uint32 _Hash);
		constexpr CStringAndHash(CAssertAddedToStringCache _Dummy, NStr::CStr const &_String, uint32 _Hash);
		template <umint tf_nChars>
		constexpr CStringAndHash(NStr::TCStrConstDataAndStr<tf_nChars, ch8> const &_String);
		CStringAndHash(CStringAndHash &&_Other) = default;
		CStringAndHash(CStringAndHash const &_Other) = default;

		DMibReturnsPart() constexpr operator NStr::CStr const & () const;

		auto operator <=> (CStringAndHash const &_Right) const noexcept = default;

		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;

		uint32 m_Hash = 0;
		NStr::CStr m_String;
	};
}

#include "Malterlib_BuildSystem_StringCache.hpp"
