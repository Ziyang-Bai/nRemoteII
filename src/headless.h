// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QJsonObject>
#include <iosfwd>

namespace nremote {

struct AgentInfo;
class ITransport;

QJsonObject agentJson(const AgentInfo &info);
int runHeadless(ITransport &transport, std::istream &input, std::ostream &output);

} // namespace nremote
