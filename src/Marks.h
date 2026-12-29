// Crime and law layer on Hush Money. GPL-3.0 (LICENSE.txt).
// A quest marker over everyone who saw you and hasn't told yet.
#pragma once

namespace Marks
{
	void OnDataLoaded();
	void Update();  // once a second
	void Revert();
}
