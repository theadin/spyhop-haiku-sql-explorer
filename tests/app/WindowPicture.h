#pragma once

#include <string>

class BView;
class BWindow;

// Draws a view and everything in it into a PNG file. The screen is not used, so this also works while the screen saver runs,
// and nothing else that is open gets into the picture. The window of the view has to be locked. False when it failed.
//
// The view moves to the picture's own window and back for this, so messages that arrive meanwhile can be lost. Only
// use it when nothing is running.
bool SaveViewPicture(BView* view, const std::string& path);

// The same for all views of a dialog. Its layout is lost, so do this last.
bool SaveDialogPicture(BWindow* window, const std::string& path);
