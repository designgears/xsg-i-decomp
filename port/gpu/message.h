// xsg-gpu --message TITLE TEXT (message.cpp)
#pragma once

namespace xsgmsg {
// The message box when argv asks for one: its exit code; -1 when argv does not (the renderer starts as always)
int Run(int argc, char** argv);
}
