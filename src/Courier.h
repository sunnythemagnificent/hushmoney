// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// A murder is carried to the other holds by a courier you can find and stop.
#pragma once
#include "State.h"

namespace Courier
{
	void OnDataLoaded();
	void Update(float a_now);
	void Drop(Law::Case& a_case);  // the case is over: nobody needs telling
	void Revert();
}
