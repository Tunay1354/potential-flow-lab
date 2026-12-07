// settings_from_1x.h — 2.0 keeps settings of its own (his choice, V2-19: the two versions never change each other's),
// but on its first start it copies once what 1.x remembers that means the same in 2.0: the keyboard shortcuts (the
// same command ids), the export choices and folder (the same JSON), Open recent and the last folder, ρ of the Surface
// pressure panel, the old "live update while dragging" switch and whether the beaver was switched off (V2-21). Not
// copied: the panel layout (another format), the GPU limits (1.x's measurements), the beaver's start count and "tour
// offered" (2.0 greets as a new program).
#pragma once

#include <QSettings>
#include <QStringList>

namespace flowy::settings {

inline constexpr const char *COPIED_KEY = "settings/copied_from_1x";   // when it was done (it is done once)

// the keys of `from` (1.x) that 2.0 takes over; a key 2.0 has already is kept. Returns the keys copied.
QStringList copyFrom1x(QSettings &from, QSettings &to);

// at the start (main.cpp): once per settings folder, from 1.x's (…\IZTECH\Flowy). Never for the tests (their own
// FLOWY_SETTINGS_NAME: they must not read his 1.x). Returns the keys copied (empty: done before / nothing there).
QStringList copyFrom1xOnce();

}  // namespace flowy::settings
