// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// A murder is carried to the other holds by a courier you can find and stop.
#pragma once
#include "State.h"

namespace Courier
{
	void OnDataLoaded();
	void Update(float a_now);
	void Answer(RE::Actor* a_courier, bool a_buy);  // a dialogue line said to them
	void Drop(Law::Case& a_case);  // the case is over: nobody needs telling
	void Revert();
}
