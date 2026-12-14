# The 3D view on a phone: a manual check list

The lab's touch navigation (ticket WEBNAV, `docs/spec/navigation.md` "Touch screen") was tested on Chromium with
emulated touch only. This list is for a real iPhone in Safari. It takes about 10 minutes.

## Before you start

1. Open the lab on the phone with a small model (one of the samples).
2. Hold the phone upright. Wait until the model is drawn.
3. Do the 12 gestures in order. For each, note "ok" or what happened.
4. At the end, open the Performance panel (the gauge icon at the top). Tap **Copy diagnostics**. Paste the text into
   a message. The text has the last 60 seconds of touches, gestures and frame times, and the phone's screen data. It
   has nothing of the model.

If something goes wrong, do step 4 immediately: the text keeps only 60 seconds.

## The gestures

| # | Do this | It should do this | It must not do this |
|---|---|---|---|
| 1 | Drag one finger slowly left and right across the model | The model turns about the point under your finger. A small dot shows that point | The page scrolls, bounces or shows its address bar |
| 2 | Tap an element once, without moving | The element is selected (pink). Its name shows | The model turns |
| 3 | Put a finger on an element, move it about 1 cm, lift it | The model turns a little. Nothing is selected | The element is selected |
| 4 | Double-tap an element | The view fits that element | The page zooms |
| 5 | Double-tap empty space | The view fits the whole model | The page zooms |
| 6 | Pinch two fingers apart over a corner of the model | The model zooms in. The corner stays between your fingers | The page zooms (the bars get bigger) |
| 7 | Put two fingers down and move both together | The model slides with your fingers | The model turns or jumps |
| 8 | During a pinch, lift one finger and keep moving the other | The model turns smoothly from where it is | The model jumps |
| 9 | Hold one finger still on an element for 1 second | The context menu opens. The element is selected | A text selection or the iOS callout (Copy, Look Up) appears |
| 10 | Tap a face of the view cube (top right): TOP, then FRONT | The view turns to look from that face | The tap is missed or picks a corner instead |
| 11 | Switch to another app for 30 seconds, then come back | The model is drawn again (maybe after a short "redraws" message) | A blank grey view that stays |
| 12 | Turn the phone on its side, then back upright | The view fills the screen each time, the model is not stretched for more than a moment | The view stays stretched or cut |

## Also note

- The iPhone model and the iOS version (Settings › General › About).
- Whether Low Power Mode was on.
- Whether the frame rate felt smooth during gestures 1, 6 and 7.
- If the tab reloaded by itself: the lab then says "The last load did not finish" and asks before it opens the model
  again. Note the size that it shows.

## What the emulation could not test

Chromium's touch emulation sends touch and pointer events, but it is not Safari. These were not tested:

- Safari's own gesture events (`gesturestart`, `gesturechange`) during a real pinch. The lab cancels them on the 3D
  view and reads the fingers from pointer events.
- The 300 ms tap delay and double-tap zoom. The view sets `touch-action: none` and the shell `manipulation`, which
  remove them in Safari 13 and later.
- The long-press callout and text selection (`-webkit-touch-callout: none` is set).
- Safari's bars hiding or showing, and the canvas resize that follows. The lab keeps the picture during a size change
  and resizes once the size settles (150 ms) or the fingers lift.
- The WebGL context lost when the tab goes to the background. The lab asks the browser to restore it and rebuilds the
  view. Chromium's `WEBGL_lose_context` tested the rebuild only.
- The tab's memory limit. iOS closes a tab that uses too much memory and reloads it.
