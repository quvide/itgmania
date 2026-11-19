#include "TechCounts.h"

#include <algorithm>
#include <string>
#include <vector>

#include "EnumHelper.h"
#include "GameConstantsAndTypes.h"
#include "LuaBinding.h"
#include "LuaManager.h"
#include "RageUtil.h"

// TechCounts methods
TechCounts::TechCounts() { MakeUnknown(); }

void TechCounts::MakeUnknown() {
  FOREACH_ENUM(TechCountsCategory, rc) { (*this)[rc] = TECHCOUNTS_VAL_UNKNOWN; }
}

void TechCounts::Zero() {
  FOREACH_ENUM(TechCountsCategory, rc) { (*this)[rc] = 0; }
}

std::string TechCounts::ToString(int iMaxValues) const {
  if (iMaxValues == -1) {
    iMaxValues = NUM_TechCountsCategory;
  }
  iMaxValues = std::min(iMaxValues, (int)NUM_TechCountsCategory);

  std::vector<std::string> asTechCounts;
  for (int r = 0; r < iMaxValues; r++) {
    asTechCounts.push_back(ssprintf("%.3f", (*this)[r]));
  }

  return join(",", asTechCounts);
}

void TechCounts::FromString(std::string sTechCounts) {
  std::vector<std::string> saValues;
  split(sTechCounts, ",", saValues, true);

  if (saValues.size() != NUM_TechCountsCategory) {
    MakeUnknown();
    return;
  }

  FOREACH_ENUM(TechCountsCategory, rc) {
    (*this)[rc] = StringToFloat(saValues[rc]);
  }
}

// lua start
class LunaTechCounts : public Luna<TechCounts> {
 public:
  static int GetValue(T* p, lua_State* L) {
    lua_pushnumber(L, (*p)[Enum::Check<TechCountsCategory>(L, 1)]);
    return 1;
  }

  LunaTechCounts() { ADD_METHOD(GetValue); }
};

LUA_REGISTER_CLASS(TechCounts)

/*
 * (c) 2023 Michael Votaw
 * All rights reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, and/or sell copies of the Software, and to permit persons to
 * whom the Software is furnished to do so, provided that the above
 * copyright notice(s) and this permission notice appear in all copies of
 * the Software and that both the above copyright notice(s) and this
 * permission notice appear in supporting documentation.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
 * OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
 * THIRD PARTY RIGHTS. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS
 * INCLUDED IN THIS NOTICE BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT
 * OR CONSEQUENTIAL DAMAGES, OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS
 * OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
 * OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 */
