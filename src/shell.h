#pragma once
#include "transform.h"
#include "ui.h"

#include <optional>

std::optional<bool> sendToLensZsh(int parent, const std::function<bool()> &focused,
                                   Command command, const Options &options, Language current);
class Access;
class Desktop;
QString sendToKonsole(int terminal, const std::function<bool()> &focused, Command command,
                      const Options &options, const Transform &transform, Access &access, Desktop &desktop);
int terminalCommand(const QStringList &arguments);
int filterText(const QStringList &arguments);
