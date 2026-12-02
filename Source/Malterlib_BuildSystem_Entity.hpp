// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NBuildSystem
{
	void CEntity::f_CheckParents() const
	{
		fp_CheckParents();
	}

	bool CEntity::f_IsRemovedAfterExpansion() const
	{
		return m_pParent.f_GetBits() != 0;
	}

	void CEntity::f_SetRemoveAfterExpansion()
	{
		m_pParent.f_SetBits(1);
	}

	template <typename tf_CStr>
	void CEntityKey::f_Format(tf_CStr &o_Str) const
	{
		o_Str += typename tf_CStr::CFormat("{}:{}") << fg_EntityTypeToStr(m_Type) << m_Name;
	}
}
