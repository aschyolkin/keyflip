#pragma once
#include "transform.h"
#include "ui.h"

#include <optional>

std::optional<bool> sendToLensZsh(int parent, const std::function<bool()> &focused,
                                   Command command, const Options &options, Language current);
bool sendToZsh(int terminal, const std::function<bool()> &focused, Command command,
               const Options &options, Language current);
int terminalCommand(const QStringList &arguments);
int filterText(const QStringList &arguments);
