#ifndef LINEWREN_SETTINGS_H
#define LINEWREN_SETTINGS_H

#include <Files.h>
#include <Quickdraw.h>

enum { kSettingsRootLimit = 8, kRecentFileLimit = 8 };
enum { kCounterWords, kCounterCharacters, kCounterHidden };

typedef struct {
    short theme;
    short points;
    signed char lineSpacing;
    Boolean sidebarVisible;
    Boolean typewriter;
    unsigned char focusMode;
    Boolean outlineVisible;
    Boolean liveSpelling;
    Boolean monospace;
    unsigned char counter;
    Rect window;
    Str63 font;
    FSSpec roots[kSettingsRootLimit];
    unsigned rootCount;
    FSSpec recent[kRecentFileLimit];
    unsigned recentCount;
} AppSettings;

void SettingsDefaults(AppSettings *settings);
OSErr SettingsLoad(AppSettings *settings);
OSErr SettingsSave(const AppSettings *settings);
void SettingsRememberFile(AppSettings *settings, const FSSpec *file);

#ifdef LINEWREN_SMOKE_TEST
const char *SettingsSmokeSave(void);
Boolean SettingsSmokeRecent(const AppSettings *settings);
#endif

#endif
