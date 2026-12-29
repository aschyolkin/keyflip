#pragma once
#include "ui.h"
#include "transform.h"
#include <optional>

class Desktop;
class Access;
int x11PrimaryPid();
// Empty optional means that the target isn't supported by this backend.
std::optional<QString> dispatchIntegrated(Desktop &, Command, const Options &);
std::optional<QString> xedit(Desktop &, Access *, Command, const Transform &, const Options &,
                             const QString &knownSelection = {}, bool readOnly = false, bool codeField = false);
