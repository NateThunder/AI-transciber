# Chat issues

## 2026-12-27 — Codex panel and pending feedback (resolved)

Send a prompt in the desktop Assistant. The old flat prompt and separate text buttons gave no animated feedback while the CLI ran. The requested VS Code appearance needed a rounded composer and visible pending state. In src/gui/Studio.cpp the request now starts a 350 ms dot timer and swaps Send for Stop. The shared completion path restores idle controls. Score options and authentication are unchanged.

All three Release CTest suites passed. In tests/editor_check.cpp, MT_TEST_CHAT=1 with MT_EDITOR_PREVIEW set to a PNG verified one through three dots and idle restoration after a live guitar tuning reply. Inspected the Windows capture with QT_SCALE_FACTOR_ROUNDING_POLICY=Floor. Default native scaling failed an unrelated piano pixel assertion at line 152 before chat. Offscreen capture needed QT_QPA_FONTDIR set to Windows Fonts. Cancellation and failure paths were reviewed but not exercised.

### 2026-12-27 follow-up — ChatGPT toolbar panel

The user reported no visible change. The shortcut and running process both used build-merge. Opening ChatGPT from the toolbar still showed the old layout because the first change covered only Assistant. Updated src/gui/AgentPanel.cpp and .h to style the separate ChatGPT dock, group connection controls in Settings and animate dots while a request is pending. Stop aborts the reply. The exact dock originally viewed by the user remains unconfirmed.

Release build-phrase passed score, jazz and editor. The MT_AGENT_PREVIEW check in tests/editor_check.cpp exercises the ChatGPT dock directly, switches it to pending, waits for three dots and checks idle restoration. Inspected the Windows preview. Visual change verified. Live API submission and cancellation remain untested.
