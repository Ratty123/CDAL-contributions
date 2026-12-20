CDAL Companion  /  UI Designer
Private Windows test build

Open cdal-designer.exe and keep resources beside it. The app can run offline.
Revision.txt identifies the source. SHA256SUMS.txt lists the shipped files.
Keep your drafts outside this folder so an upgrade leaves them intact.

For MCP, open your project in UI Designer. Select MCP and Copy configuration.
Paste it into your client and restart the server. Copy again after moving
the kit or changing projects. The command points at this kit's own server.
Without a project folder you can edit in memory. See Designer guide.md.

Testing in the game
The two DLLs in Game plugins belong together. Opening the app installs
neither one. This test assumes an existing compatible CDAL and BSX setup.
With the game closed, back up both plugins, their settings and BSX/ui_skins
outside the game. Install the two DLLs into bin64/BSX/plugins. Keep your
own INI files and scripts. Restore both DLLs together to go back.

The experimental overlay is off by default. It can conflict with Steam
Overlay when FSR frame generation is active. Only opt in deliberately.
For direct Push Live, the Lua developer bridge must already be enabled.
It allows local commands. Keep it off for ordinary play.

Crimson Frame test
1. Press F10 and choose Crimson Frame. Set UI scale to 100%. In Designer
   choose the same mod, view and tab. Display > Match game uses the last
   recorded game viewport. Check for 3440 x 1440 at 100%. Canvas zoom is
   independent. Compare the same window size and state in both views.
2. Keep the mod preview open with Follow game selected. Change the in-game
   overlay theme and check that the preview updates. Restore the theme.
3. Compare Camera Studio in the hub and in Own Window. Widen and narrow
   the window. Check columns, text and scrolling in Character & Pose.
4. Save a copy of the skin first. Change a visible style, press Push Live
   and check that the game updates. Restore the style and push again.
   A file save by itself does not confirm the game applied the change.
5. Set a shortcut. Enable Free camera, choose Pin & Play and move. F10
   returns to editing. Press F10 or Esc to resume play. Shift+F10 hides
   or restores the pinned window. Check that the shortcut shows just
   this mod. Turn off Free camera and restore your original settings.
