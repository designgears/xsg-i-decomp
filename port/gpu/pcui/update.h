/* Whether a newer version of the port has been released (port/docs/MENU.md, "Update check").  Asked only while
 * [game] update_check is on, once at the title, or by hand on the About page.  Nothing is ever downloaded or started. */
#pragma once
#include <string>

namespace pcui {

void UpdatePoll();                             // at the title, once per frame: asks once when the setting is on
void UpdateAsk();                              // now
std::string UpdateLine();                      // what is known, for the About page
std::string UpdateNew();                       // the newer version's name, "v0.1.49"; "" none known
void UpdateOpen();                             // the releases' page in the browser

}  // namespace pcui
