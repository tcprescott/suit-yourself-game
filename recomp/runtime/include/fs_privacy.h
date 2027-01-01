// The online agreement: a player accepts it before the game first uses our server, for online play or for phones. Also
// the privacy policy, which is a page on our relay (relay/public/privacy.html). See docs/privacy.md.
//
// The agreement is about the server that the game uses, not about the game or its code. When Config.toml names another
// server, the player is told that somebody else runs it, and their answer counts for that server only.
#pragma once

#include <functional>
#include <string>

namespace FsGameMenu { struct Screen; }

namespace FsPrivacy {

// Whether this player has accepted the agreement as it is now. Nothing may connect to the relay before.
bool Accepted();
// Whether they have said yes or no. Only those who haven't are asked without choosing something online.
bool Answered();
// Kept in Config.toml. Taking it back closes the rooms that are open.
void SetAccepted(bool accepted);

// The screen that explains it and asks. `then` hears whether it is accepted, also when the player goes back without an
// answer, and has to open what comes next. `needed`: the player chose something that doesn't work without it.
const FsGameMenu::Screen& Question(std::function<void(bool accepted)> then, bool needed = true);

// The same in a window of the menu bar.
void DrawAgreement();

// Opens the policy in the player's browser.
void OpenPolicy();

} // namespace FsPrivacy
