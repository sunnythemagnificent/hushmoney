// SPDX-License-Identifier: MIT
/*
 * UIHOLDMenuAPI.h - the UIHOLD menu kit for SKSE plugins (UIHOLD 0.1.187 and later).
 * Trimmed of its long notes from the copy UIHOLD ships in Data\Source\UIHOLDMenuAPI.
 *
 * MIT License
 *
 * Copyright (c) 2026 Seth Summers
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#pragma once

#include <stdint.h>

struct HINSTANCE__;
using UIHOLDMenuAPI_FARPROC = __int64(__stdcall*)();
extern "C" __declspec(dllimport) HINSTANCE__* __stdcall GetModuleHandleW(const wchar_t* lpModuleName);
extern "C" __declspec(dllimport) UIHOLDMenuAPI_FARPROC __stdcall GetProcAddress(HINSTANCE__* hModule, const char* lpProcName);

namespace UIHOLDMenuAPI
{
	inline constexpr uint32_t kVersion1 = 1;

	using AnswerFn = void (*)(const char* a_id, int32_t a_tab, const char* a_text, void* a_user);

	struct API1
	{
		uint32_t version;
		uint32_t size;

		int32_t (*KitVersion)();
		bool (*IsReady)();
		bool (*IsOpen)();

		int32_t (*Begin)(const char* a_modName, const char* a_title);
		bool (*AddTab)(int32_t a_h, const char* a_name);
		bool (*AddRow)(int32_t a_h, const char* a_id, const char* a_label, const char* a_right, const char* a_note);
		bool (*AddHeading)(int32_t a_h, const char* a_text);
		bool (*AddMeter)(int32_t a_h, const char* a_label, float a_value, float a_max, const char* a_text);
		bool (*AddText)(int32_t a_h, const char* a_text);
		bool (*AddInput)(int32_t a_h, const char* a_id, const char* a_label, const char* a_default);
		bool (*AddButton)(int32_t a_h, const char* a_id, const char* a_label);
		bool (*SetTab)(int32_t a_h, int32_t a_tab);
		bool (*Cancel)(int32_t a_h);

		bool (*Open)(int32_t a_h, const char* a_event, AnswerFn a_answer, void* a_user);

		uint32_t (*GetText)(char* a_buf, uint32_t a_size);
	};

	[[nodiscard]] inline const API1* Get()
	{
		HINSTANCE__* const dll = ::GetModuleHandleW(L"UIHOLD.dll");
		if (!dll) {
			return nullptr;
		}
		using GetFn = const void* (*)(uint32_t);
		const auto fn = reinterpret_cast<GetFn>(::GetProcAddress(dll, "UIHOLDMenu_GetAPI"));
		if (!fn) {
			return nullptr;
		}
		const auto* api = static_cast<const API1*>(fn(kVersion1));
		return api && api->version >= kVersion1 && api->size >= sizeof(API1) ? api : nullptr;
	}
}
