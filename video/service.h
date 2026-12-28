// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <memory>
#include <C2Component.h>
#include <util/C2InterfaceHelper.h>

struct Kind { const char *name, *type; uint32_t codec; };	// codec as in own-video.h
extern const Kind kinds[3];
constexpr uint32_t LARGEST = 4096, SMALLEST = 64;	// What the chip takes

std::shared_ptr<C2ComponentInterface> make_interface(const Kind &, c2_node_id_t, const std::shared_ptr<C2ReflectorHelper> &);
std::shared_ptr<C2Component> make_component(const Kind &, c2_node_id_t, const std::shared_ptr<C2ReflectorHelper> &);
