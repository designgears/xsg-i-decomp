/* Reading aloud on the Mac (aloud.h): VoiceOver says it when it is on, as an announcement; else the system's voice,
 * AVSpeechSynthesizer.  AVFoundation is opened when the first line is said, not linked: with the setting off it is never
 * loaded.  Called on the voice's thread (aloud.cpp); the announcement goes to the main thread, AppKit's. */
#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>

#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pcui {
namespace {
id g_synth;                  // AVSpeechSynthesizer
float g_rate = 0.5f;         // AVSpeechUtterance's: 0.5 its usual pace
bool g_mute;                 // the test's
NSString* g_lang;            // a BCP 47 code, nil: the system's voice

NSString* Ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
}  // namespace

bool MacVoiceOpen(std::string* what) {
    @autoreleasepool {
        dlopen("/System/Library/Frameworks/AVFoundation.framework/AVFoundation", RTLD_LAZY | RTLD_LOCAL);
        Class synth = NSClassFromString(@"AVSpeechSynthesizer");
        if (synth) g_synth = [[synth alloc] init];
        *what = g_synth ? "VoiceOver when it is on, else AVSpeechSynthesizer" : "VoiceOver when it is on (no AVSpeechSynthesizer)";
        return true;
    }
}

void MacVoiceSay(const std::string& s, bool cut) {
    @autoreleasepool {
        NSString* text = Ns(s);
        if ([[NSWorkspace sharedWorkspace] isVoiceOverEnabled]) {
            [text retain];
            dispatch_async(dispatch_get_main_queue(), ^{
                NSDictionary* info = @{NSAccessibilityAnnouncementKey : text,
                                       NSAccessibilityPriorityKey : @(cut ? NSAccessibilityPriorityHigh : NSAccessibilityPriorityMedium)};
                id to = [NSApp mainWindow] ?: NSApp;
                NSAccessibilityPostNotificationWithUserInfo(to, NSAccessibilityAnnouncementRequestedNotification, info);
                [text release];
            });
            return;
        }
        if (!g_synth) return;
        Class utterance = NSClassFromString(@"AVSpeechUtterance"), voice = NSClassFromString(@"AVSpeechSynthesisVoice");
        AVSpeechUtterance* u = [utterance speechUtteranceWithString:text];
        u.rate = g_rate;
        if (g_mute) u.volume = 0;
        if (g_lang) u.voice = [voice voiceWithLanguage:g_lang];
        if (cut) [(AVSpeechSynthesizer*)g_synth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
        [(AVSpeechSynthesizer*)g_synth speakUtterance:u];
    }
}

void MacVoiceSet(int rate, const std::string& lang) {
    // the usual pace at 100 %, about three times as fast at 300
    g_rate = float(std::clamp(0.5 + 0.5 * std::log(rate / 100.0) / std::log(3.0), 0.1, 1.0));
    [g_lang release];
    g_lang = lang.empty() ? nil : [Ns(lang) retain];
}

void MacVoiceMute() { g_mute = true; }
bool MacVoiceSpeaks() { return g_synth && [(AVSpeechSynthesizer*)g_synth isSpeaking]; }

void MacVoiceStop() {
    if (g_synth) [(AVSpeechSynthesizer*)g_synth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
}

}  // namespace pcui
