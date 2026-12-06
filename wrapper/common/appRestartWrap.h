#pragma once

// Starting the app again once its window has closed (after the sample kits are downloaded, or an
// update is installed). request(): the window then closes, asking about unsaved changes as usual;
// cancel(): that close was called off. main() calls launch() when the window closed for it.
namespace appRestartWrap {

void request();
void cancel();
bool requested();
// A new copy of the app: the AppImage itself when running from one (its mount goes away with
// this process), else the installed AppRun, else this program.
bool launch();

} // namespace appRestartWrap
