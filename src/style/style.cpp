#include "style/style.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>

#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/theme/token_ids.generated.h"
#include "drawgui/theme/theme.h"

namespace dg::style {
namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
    s.remove_prefix(1);
  }
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
    s.remove_suffix(1);
  }
  return s;
}

// Splits at top-level `sep` (not inside parentheses / quotes).
std::vector<std::string_view> split_top(std::string_view s, char sep, bool whitespace = false) {
  std::vector<std::string_view> out;
  int depth = 0;
  char quote = 0;
  std::size_t start = 0;
  for (std::size_t i = 0; i <= s.size(); ++i) {
    const bool end = i == s.size();
    const char c = end ? '\0' : s[i];
    if (!end) {
      if (quote != 0) {
        quote = c == quote ? 0 : quote;
        continue;
      }
      if (c == '"' || c == '\'') {
        quote = c;
        continue;
      }
      if (c == '(') {
        ++depth;
      } else if (c == ')') {
        --depth;
      }
    }
    const bool is_sep = end || (depth == 0 && (whitespace ? std::isspace(static_cast<unsigned char>(c)) != 0
                                                          : c == sep));
    if (is_sep) {
      const std::string_view piece = trim(s.substr(start, i - start));
      if (!piece.empty()) {
        out.push_back(piece);
      }
      start = i + 1;
    }
  }
  return out;
}

bool parse_float(std::string_view s, float& out, std::string_view* unit = nullptr) {
  const std::string tmp(s);
  char* end = nullptr;
  const double v = std::strtod(tmp.c_str(), &end);
  if (end == tmp.c_str()) {
    return false;
  }
  out = static_cast<float>(v);
  const std::string_view rest(end);
  if (unit != nullptr) {
    *unit = s.substr(static_cast<std::size_t>(end - tmp.c_str()));
  } else if (!rest.empty()) {
    return false;
  }
  return true;
}

bool hex_digit(char c, int& v) {
  if (c >= '0' && c <= '9') {
    v = c - '0';
  } else if (c >= 'a' && c <= 'f') {
    v = c - 'a' + 10;
  } else if (c >= 'A' && c <= 'F') {
    v = c - 'A' + 10;
  } else {
    return false;
  }
  return true;
}

std::uint8_t clamp8(float v) {
  return static_cast<std::uint8_t>(std::clamp(v + 0.5F, 0.0F, 255.0F));
}

bool parse_literal_color(std::string_view t, Color& out) {
  if (t == "transparent") {
    out = Color{};
    return true;
  }
  if (t == "white") {
    out = Color::rgba(255, 255, 255);
    return true;
  }
  if (t == "black") {
    out = Color::rgba(0, 0, 0);
    return true;
  }
  if (!t.empty() && t[0] == '#') {
    int d[8] = {};
    const std::size_t n = t.size() - 1;
    if (n != 3 && n != 6 && n != 8) {
      return false;
    }
    for (std::size_t i = 0; i < n; ++i) {
      if (!hex_digit(t[i + 1], d[i])) {
        return false;
      }
    }
    if (n == 3) {
      out = Color::rgba(static_cast<std::uint8_t>(d[0] * 17), static_cast<std::uint8_t>(d[1] * 17),
                        static_cast<std::uint8_t>(d[2] * 17));
    } else {
      out = Color::rgba(static_cast<std::uint8_t>((d[0] << 4) | d[1]),
                        static_cast<std::uint8_t>((d[2] << 4) | d[3]),
                        static_cast<std::uint8_t>((d[4] << 4) | d[5]),
                        n == 8 ? static_cast<std::uint8_t>((d[6] << 4) | d[7]) : std::uint8_t{255});
    }
    return true;
  }
  if (t.starts_with("rgb") && t.back() == ')') {
    const std::size_t open = t.find('(');
    if (open == std::string_view::npos) {
      return false;
    }
    const auto parts = split_top(t.substr(open + 1, t.size() - open - 2), ',');
    if (parts.size() < 3 || parts.size() > 4) {
      return false;
    }
    float c[4] = {0, 0, 0, 1};
    for (std::size_t i = 0; i < parts.size(); ++i) {
      std::string_view unit;
      if (!parse_float(parts[i], c[i], &unit)) {
        return false;
      }
      if (unit == "%") {
        c[i] = i == 3 ? c[i] / 100.0F : c[i] * 2.55F;
      }
    }
    out = Color::rgba(clamp8(c[0]), clamp8(c[1]), clamp8(c[2]), clamp8(c[3] * 255.0F));
    return true;
  }
  return false;
}

// "var(--color-primary-hover)" -> token id of "color.primary-hover".
std::optional<std::uint16_t> parse_var(std::string_view t) {
  if (!t.starts_with("var(") || t.back() != ')') {
    return std::nullopt;
  }
  std::string name(trim(t.substr(4, t.size() - 5)));
  if (!name.starts_with("--")) {
    return std::nullopt;
  }
  name.erase(0, 2);
  const std::size_t dash = name.find('-');
  if (dash != std::string::npos) {
    name[dash] = '.';
  }
  const std::optional<dg_token_id> id = token_id_for_name(name);
  if (!id.has_value()) {
    return std::nullopt;
  }
  return *id;
}

bool is_length_prop(std::uint16_t prop) {
  return prop == DG_PROP_WIDTH || prop == DG_PROP_HEIGHT || prop == DG_PROP_MIN_WIDTH ||
         prop == DG_PROP_MAX_WIDTH || prop == DG_PROP_MIN_HEIGHT || prop == DG_PROP_MAX_HEIGHT;
}

Decl make_value(std::uint16_t prop, PropValue v) {
  Decl d;
  d.prop = prop;
  d.value = v;
  return d;
}

bool push_color(std::uint16_t prop, std::string_view t, std::vector<Decl>& out) {
  Color c;
  if (parse_literal_color(t, c)) {
    out.push_back(make_value(prop, PropValue::color(c)));
    return true;
  }
  if (const auto token = parse_var(t)) {
    Decl d;
    d.prop = prop;
    d.kind = Decl::Kind::kTokenColor;
    d.token = *token;
    out.push_back(d);
    return true;
  }
  return false;
}

// A number / length / percentage / auto / var(--int-token).
bool push_len(std::uint16_t prop, std::string_view t, std::vector<Decl>& out) {
  if (const auto token = parse_var(t)) {
    Decl d;
    d.prop = prop;
    d.kind = Decl::Kind::kTokenInt;
    d.token = *token;
    out.push_back(d);
    return true;
  }
  if (t == "auto") {
    if (!is_length_prop(prop)) {
      return false;
    }
    out.push_back(make_value(prop, PropValue::auto_length()));
    return true;
  }
  float v = 0;
  std::string_view unit;
  if (!parse_float(t, v, &unit)) {
    return false;
  }
  if (unit == "%") {
    if (!is_length_prop(prop)) {
      return false;
    }
    out.push_back(make_value(prop, PropValue::percent(v)));
    return true;
  }
  if (!unit.empty() && unit != "px") {
    return false;
  }
  out.push_back(make_value(prop, is_length_prop(prop) ? PropValue::length(v) : PropValue::number(v)));
  return true;
}

// 1-4 value box shorthand -> t, r, b, l.
bool four(const std::vector<std::string_view>& v, std::string_view out[4]) {
  if (v.empty() || v.size() > 4) {
    return false;
  }
  out[0] = v[0];
  out[1] = v.size() > 1 ? v[1] : v[0];
  out[2] = v.size() > 2 ? v[2] : v[0];
  out[3] = v.size() > 3 ? v[3] : out[1];
  return true;
}

bool push_four(const std::uint16_t props[4], std::string_view value, std::vector<Decl>& out) {
  std::string_view s[4];
  if (!four(split_top(value, 0, true), s)) {
    return false;
  }
  for (int i = 0; i < 4; ++i) {
    if (!push_len(props[i], s[i], out)) {
      return false;
    }
  }
  return true;
}

bool push_enum(std::uint16_t prop, std::string_view t,
               std::initializer_list<std::pair<std::string_view, std::uint32_t>> names,
               std::vector<Decl>& out) {
  for (const auto& [name, ordinal] : names) {
    if (t == name) {
      out.push_back(make_value(prop, PropValue::option(ordinal)));
      return true;
    }
  }
  return false;
}

std::string unquote(std::string_view s) {
  s = trim(s);
  if (s.size() >= 2 && (s.front() == '"' || s.front() == '\'') && s.back() == s.front()) {
    s = s.substr(1, s.size() - 2);
  }
  return std::string(s);
}

// Text properties a child inherits when no rule declares them.
bool inherited(std::uint16_t prop) {
  return prop == DG_PROP_TEXT_COLOR || prop == DG_PROP_FONT_SIZE ||
         prop == DG_PROP_FONT_WEIGHT || prop == DG_PROP_FONT_FAMILY ||
         prop == DG_PROP_TEXT_ALIGN;
}
constexpr std::uint16_t kInheritedProps[] = {DG_PROP_TEXT_COLOR, DG_PROP_FONT_SIZE,
                                             DG_PROP_FONT_WEIGHT, DG_PROP_FONT_FAMILY,
                                             DG_PROP_TEXT_ALIGN};

// What a prop goes back to when no rule declares it any more.
Resolved initial_value(std::uint16_t prop) {
  Resolved r;
  r.prop = prop;
  r.value = PropValue::number(0.0F);
  switch (prop) {
    case DG_PROP_WIDTH:
    case DG_PROP_HEIGHT:
    case DG_PROP_MIN_WIDTH:
    case DG_PROP_MAX_WIDTH:
    case DG_PROP_MIN_HEIGHT:
    case DG_PROP_MAX_HEIGHT:
      r.value = PropValue::auto_length();
      break;
    case DG_PROP_BACKGROUND_COLOR:
    case DG_PROP_BORDER_COLOR:
    case DG_PROP_TEXT_COLOR:
      r.value = PropValue::color(Color{});
      break;
    case DG_PROP_OPACITY:
      r.value = PropValue::number(1.0F);
      break;
    case DG_PROP_DIRECTION:
    case DG_PROP_JUSTIFY:
    case DG_PROP_ALIGN:
    case DG_PROP_ALIGN_SELF:
    case DG_PROP_CURSOR:
    case DG_PROP_TEXT_ALIGN:
      r.value = PropValue::option(0);
      break;
    case DG_PROP_VISIBLE:
      r.value = PropValue::boolean(true);
      break;
    case DG_PROP_FONT_WEIGHT:
      r.value = PropValue::number(400.0F);
      break;
    case DG_PROP_SHADOW:
      r.kind = Decl::Kind::kShadow;
      r.extra = std::make_shared<Extra>(Extra{ShadowStyle{}, true, {}});
      break;
    case DG_PROP_FONT_FAMILY:
      r.kind = Decl::Kind::kText;
      r.extra = std::make_shared<Extra>();
      break;
    default:
      break;
  }
  return r;
}

}  // namespace

bool Resolved::same(const Resolved& o) const {
  if (prop != o.prop || kind != o.kind || !(value == o.value)) {
    return false;
  }
  if (extra == o.extra) {
    return true;
  }
  if (extra == nullptr || o.extra == nullptr) {
    return false;
  }
  return extra->shadow == o.extra->shadow && extra->shadow_none == o.extra->shadow_none &&
         extra->text == o.extra->text;
}

bool parse_declaration(std::string_view name, std::string_view value, std::vector<Decl>& out) {
  name = trim(name);
  value = trim(value);
  const std::size_t mark = out.size();
  const auto fail = [&] {
    out.resize(mark);
    return false;
  };
  const auto tokens = split_top(value, 0, true);
  const auto one = [&](std::uint16_t prop, bool color) {
    if (tokens.size() != 1) {
      return false;
    }
    return color ? push_color(prop, tokens[0], out) : push_len(prop, tokens[0], out);
  };
  bool ok = false;
  if (name == "background" || name == "background-color") {
    ok = one(DG_PROP_BACKGROUND_COLOR, true);
  } else if (name == "color") {
    ok = one(DG_PROP_TEXT_COLOR, true);
  } else if (name == "border-color") {
    ok = one(DG_PROP_BORDER_COLOR, true);
  } else if (name == "border-width") {
    static constexpr std::uint16_t p[4] = {DG_PROP_BORDER_WIDTH_T, DG_PROP_BORDER_WIDTH_R,
                                           DG_PROP_BORDER_WIDTH_B, DG_PROP_BORDER_WIDTH_L};
    ok = push_four(p, value, out);
  } else if (name == "border") {
    static constexpr std::uint16_t w[4] = {DG_PROP_BORDER_WIDTH_T, DG_PROP_BORDER_WIDTH_R,
                                           DG_PROP_BORDER_WIDTH_B, DG_PROP_BORDER_WIDTH_L};
    ok = true;
    bool width_seen = false;
    if (tokens.size() == 1 && tokens[0] == "none") {
      for (const std::uint16_t prop : w) {
        out.push_back(make_value(prop, PropValue::number(0.0F)));
      }
      width_seen = true;
    } else {
      for (const std::string_view t : tokens) {
        float f = 0;
        if (t == "solid") {
          continue;
        }
        if (!width_seen && parse_float(t, f, nullptr) == false && !t.ends_with("px") &&
            !parse_var(t).has_value()) {
          ok = ok && push_color(DG_PROP_BORDER_COLOR, t, out);
        } else if (!width_seen && (t.ends_with("px") || std::isdigit(static_cast<unsigned char>(t[0])) != 0 ||
                                   (parse_var(t).has_value() && t.find("--size") != std::string_view::npos))) {
          width_seen = true;
          for (const std::uint16_t prop : w) {
            ok = ok && push_len(prop, t, out);
          }
        } else {
          ok = ok && push_color(DG_PROP_BORDER_COLOR, t, out);
        }
      }
    }
    ok = ok && width_seen;
  } else if (name == "border-radius") {
    static constexpr std::uint16_t p[4] = {DG_PROP_BORDER_RADIUS_TL, DG_PROP_BORDER_RADIUS_TR,
                                           DG_PROP_BORDER_RADIUS_BR, DG_PROP_BORDER_RADIUS_BL};
    ok = push_four(p, value, out);
  } else if (name == "padding") {
    static constexpr std::uint16_t p[4] = {DG_PROP_PADDING_T, DG_PROP_PADDING_R,
                                           DG_PROP_PADDING_B, DG_PROP_PADDING_L};
    ok = push_four(p, value, out);
  } else if (name == "margin") {
    static constexpr std::uint16_t p[4] = {DG_PROP_MARGIN_T, DG_PROP_MARGIN_R, DG_PROP_MARGIN_B,
                                           DG_PROP_MARGIN_L};
    ok = push_four(p, value, out);
  } else if (name == "padding-left") {
    ok = one(DG_PROP_PADDING_L, false);
  } else if (name == "padding-right") {
    ok = one(DG_PROP_PADDING_R, false);
  } else if (name == "padding-top") {
    ok = one(DG_PROP_PADDING_T, false);
  } else if (name == "padding-bottom") {
    ok = one(DG_PROP_PADDING_B, false);
  } else if (name == "margin-left") {
    ok = one(DG_PROP_MARGIN_L, false);
  } else if (name == "margin-right") {
    ok = one(DG_PROP_MARGIN_R, false);
  } else if (name == "margin-top") {
    ok = one(DG_PROP_MARGIN_T, false);
  } else if (name == "margin-bottom") {
    ok = one(DG_PROP_MARGIN_B, false);
  } else if (name == "gap") {
    ok = one(DG_PROP_GAP, false);
  } else if (name == "opacity") {
    ok = one(DG_PROP_OPACITY, false);
  } else if (name == "width") {
    ok = one(DG_PROP_WIDTH, false);
  } else if (name == "height") {
    ok = one(DG_PROP_HEIGHT, false);
  } else if (name == "min-width") {
    ok = one(DG_PROP_MIN_WIDTH, false);
  } else if (name == "max-width") {
    ok = one(DG_PROP_MAX_WIDTH, false);
  } else if (name == "min-height") {
    ok = one(DG_PROP_MIN_HEIGHT, false);
  } else if (name == "max-height") {
    ok = one(DG_PROP_MAX_HEIGHT, false);
  } else if (name == "flex-grow") {
    ok = one(DG_PROP_GROW, false);
  } else if (name == "flex-shrink") {
    ok = one(DG_PROP_SHRINK, false);
  } else if (name == "flex-basis") {
    ok = one(DG_PROP_BASIS, false);
  } else if (name == "font-size") {
    ok = one(DG_PROP_FONT_SIZE, false);
  } else if (name == "font-weight") {
    if (tokens.size() == 1 && tokens[0] == "bold") {
      out.push_back(make_value(DG_PROP_FONT_WEIGHT, PropValue::number(700.0F)));
      ok = true;
    } else if (tokens.size() == 1 && tokens[0] == "normal") {
      out.push_back(make_value(DG_PROP_FONT_WEIGHT, PropValue::number(400.0F)));
      ok = true;
    } else {
      ok = one(DG_PROP_FONT_WEIGHT, false);
    }
  } else if (name == "font-family") {
    Decl d;
    d.prop = DG_PROP_FONT_FAMILY;
    d.kind = Decl::Kind::kText;
    auto extra = std::make_shared<Extra>();
    extra->text = unquote(split_top(value, ',').empty() ? value : split_top(value, ',')[0]);
    d.extra = extra;
    out.push_back(d);
    ok = true;
  } else if (name == "text-align") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_TEXT_ALIGN, tokens[0],
                   {{"left", 0}, {"start", 0}, {"center", 1}, {"right", 2}, {"end", 2}}, out);
  } else if (name == "flex-direction") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_DIRECTION, tokens[0],
                   {{"row", DG_DIRECTION_ROW}, {"column", DG_DIRECTION_COLUMN},
                    {"row-reverse", DG_DIRECTION_ROW_REVERSE},
                    {"column-reverse", DG_DIRECTION_COLUMN_REVERSE}},
                   out);
  } else if (name == "justify-content") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_JUSTIFY, tokens[0],
                   {{"flex-start", DG_JUSTIFY_START}, {"start", DG_JUSTIFY_START},
                    {"flex-end", DG_JUSTIFY_END}, {"end", DG_JUSTIFY_END},
                    {"center", DG_JUSTIFY_CENTER}, {"space-between", DG_JUSTIFY_SPACE_BETWEEN},
                    {"space-around", DG_JUSTIFY_SPACE_AROUND},
                    {"space-evenly", DG_JUSTIFY_SPACE_EVENLY}},
                   out);
  } else if (name == "align-items") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_ALIGN, tokens[0],
                   {{"flex-start", DG_ALIGN_START}, {"start", DG_ALIGN_START},
                    {"flex-end", DG_ALIGN_END}, {"end", DG_ALIGN_END},
                    {"center", DG_ALIGN_CENTER}, {"stretch", DG_ALIGN_STRETCH},
                    {"baseline", DG_ALIGN_BASELINE}},
                   out);
  } else if (name == "align-self") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_ALIGN_SELF, tokens[0],
                   {{"auto", DG_ALIGN_SELF_AUTO}, {"flex-start", DG_ALIGN_SELF_START},
                    {"flex-end", DG_ALIGN_SELF_END}, {"center", DG_ALIGN_SELF_CENTER},
                    {"stretch", DG_ALIGN_SELF_STRETCH}},
                   out);
  } else if (name == "cursor") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_CURSOR, tokens[0],
                   {{"auto", DG_CURSOR_AUTO}, {"default", DG_CURSOR_DEFAULT},
                    {"pointer", DG_CURSOR_POINTER}, {"text", DG_CURSOR_TEXT},
                    {"not-allowed", DG_CURSOR_NOT_ALLOWED}},
                   out);
  } else if (name == "display") {
    if (tokens.size() == 1 && tokens[0] == "none") {
      out.push_back(make_value(DG_PROP_VISIBLE, PropValue::boolean(false)));
      ok = true;
    } else if (tokens.size() == 1) {
      out.push_back(make_value(DG_PROP_VISIBLE, PropValue::boolean(true)));
      ok = true;
    }
  } else if (name == "box-shadow") {
    Decl d;
    d.prop = DG_PROP_SHADOW;
    d.kind = Decl::Kind::kShadow;
    auto extra = std::make_shared<Extra>();
    if (tokens.size() == 1 && tokens[0] == "none") {
      extra->shadow_none = true;
      ok = true;
    } else if (tokens.size() >= 3 && tokens.size() <= 5) {
      float n[4] = {0, 0, 0, 0};
      std::size_t count = 0;
      ok = true;
      Color color = Color::rgba(0, 0, 0, 64);
      for (const std::string_view t : tokens) {
        std::string_view unit;
        if (count < 4 && parse_float(t, n[count], &unit) && (unit.empty() || unit == "px")) {
          ++count;
        } else if (const auto token = parse_var(t)) {
          d.token = *token;
        } else if (!parse_literal_color(t, color)) {
          ok = false;
        }
      }
      extra->shadow.offset_x = n[0];
      extra->shadow.offset_y = n[1];
      extra->shadow.blur_radius = n[2] * 0.5F;  // CSS blur radius -> Skia sigma
      extra->shadow.spread = n[3];
      extra->shadow.color = color;
      ok = ok && count >= 2;
    }
    d.extra = extra;
    if (ok) {
      out.push_back(d);
    }
  }
  return ok ? true : fail();
}

// ---------------------------------------------------------------------------
// Engine
// ---------------------------------------------------------------------------

std::uint32_t Engine::intern(std::string_view s) {
  const auto it = interned_.find(std::string(s));
  if (it != interned_.end()) {
    return it->second;
  }
  const auto id = static_cast<std::uint32_t>(interned_.size() + 1);
  interned_.emplace(std::string(s), id);
  return id;
}

std::optional<std::uint32_t> Engine::find_interned(std::string_view s) const {
  const auto it = interned_.find(std::string(s));
  return it == interned_.end() ? std::nullopt : std::optional<std::uint32_t>(it->second);
}

Engine::NodeInfo& Engine::info(NodeId id) {
  if (infos_.size() <= id.index) {
    infos_.resize(static_cast<std::size_t>(id.index) + 1);
  }
  NodeInfo& n = infos_[id.index];
  if (!n.used || !(n.id == id)) {
    n = NodeInfo{};
    n.used = true;
    n.id = id;
  }
  return n;
}

const Engine::NodeInfo* Engine::find(NodeId id) const {
  if (id.index >= infos_.size()) {
    return nullptr;
  }
  const NodeInfo& n = infos_[id.index];
  return n.used && n.id == id ? &n : nullptr;
}

void Engine::register_node(NodeId id, std::string_view type) {
  NodeInfo& n = info(id);
  n.type = type.empty() ? 0 : intern(type);
  queue(n, id);
}

void Engine::queue(NodeInfo& n, NodeId id) {
  if (!n.queued) {
    n.queued = true;
    dirty_.push_back(id);
  }
}

void Engine::invalidate(NodeId id) { queue(info(id), id); }

void Engine::invalidate_subtree(NodeId id) {
  std::vector<NodeId> stack{id};
  while (!stack.empty()) {
    const NodeId cur = stack.back();
    stack.pop_back();
    queue(info(cur), cur);
    for (const NodeId child : host_->children(cur)) {
      stack.push_back(child);
    }
  }
}

void Engine::set_classes(NodeId id, std::string_view list) {
  NodeInfo& n = info(id);
  n.classes.clear();
  for (const std::string_view c : split_top(list, 0, true)) {
    n.classes.push_back(intern(c));
  }
  if (has_combinators_) {
    invalidate_subtree(id);
  } else {
    queue(n, id);
  }
}

void Engine::add_class(NodeId id, std::string_view cls) {
  NodeInfo& n = info(id);
  const std::uint32_t c = intern(cls);
  if (std::find(n.classes.begin(), n.classes.end(), c) != n.classes.end()) {
    return;
  }
  n.classes.push_back(c);
  has_combinators_ ? invalidate_subtree(id) : queue(n, id);
}

void Engine::remove_class(NodeId id, std::string_view cls) {
  NodeInfo& n = info(id);
  const std::optional<std::uint32_t> c = find_interned(cls);
  if (!c.has_value()) {
    return;
  }
  const auto it = std::find(n.classes.begin(), n.classes.end(), *c);
  if (it == n.classes.end()) {
    return;
  }
  n.classes.erase(it);
  has_combinators_ ? invalidate_subtree(id) : queue(n, id);
}

std::string Engine::classes_of(NodeId id) const {
  const NodeInfo* n = find(id);
  std::string out;
  if (n == nullptr) {
    return out;
  }
  for (const std::uint32_t c : n->classes) {
    for (const auto& [name, v] : interned_) {
      if (v == c) {
        out += out.empty() ? "" : " ";
        out += name;
      }
    }
  }
  return out;
}

void Engine::set_name(NodeId id, std::string_view name) {
  NodeInfo& n = info(id);
  n.name = name.empty() ? 0 : intern(name);
  has_combinators_ ? invalidate_subtree(id) : queue(n, id);
}

void Engine::set_state(NodeId id, std::uint8_t bit, bool on) {
  NodeInfo& n = info(id);
  const std::uint8_t next = on ? static_cast<std::uint8_t>(n.state | bit)
                               : static_cast<std::uint8_t>(n.state & ~bit);
  if (next == n.state) {
    return;
  }
  n.state = next;
  has_combinators_ ? invalidate_subtree(id) : queue(n, id);
}

std::uint8_t Engine::state_of(NodeId id) const {
  const NodeInfo* n = find(id);
  return n == nullptr ? 0 : n->state;
}

void Engine::mark_inline(NodeId id, std::uint16_t prop) {
  NodeInfo& n = info(id);
  if (std::find(n.inline_props.begin(), n.inline_props.end(), prop) == n.inline_props.end()) {
    n.inline_props.push_back(prop);
  }
}

std::optional<Resolved> Engine::computed(NodeId id, std::uint16_t prop) const {
  const NodeInfo* n = find(id);
  if (n == nullptr) {
    return std::nullopt;
  }
  for (const Resolved& r : n->applied) {
    if (r.prop == prop) {
      return r;
    }
  }
  return std::nullopt;
}

// --- parsing ----------------------------------------------------------------

bool Engine::parse_selector(std::string_view text, Rule& rule) {
  std::size_t i = 0;
  const auto ident = [&]() {
    const std::size_t start = i;
    while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) != 0 ||
                               text[i] == '_' || text[i] == '-')) {
      ++i;
    }
    return text.substr(start, i - start);
  };
  Compound current;
  bool have = false;
  bool child_next = false;
  const auto flush = [&]() {
    if (!have) {
      return;
    }
    if (!rule.parts.empty()) {
      rule.comb.push_back(child_next ? 1 : 0);
    }
    child_next = false;
    rule.parts.push_back(std::move(current));
    current = Compound{};
    have = false;
  };
  while (i < text.size()) {
    const char c = text[i];
    if (std::isspace(static_cast<unsigned char>(c)) != 0) {
      flush();
      ++i;
    } else if (c == '>') {
      flush();
      if (rule.parts.empty()) {
        return false;
      }
      child_next = true;
      ++i;
    } else if (c == '*') {
      have = true;
      ++i;
    } else if (c == '.') {
      ++i;
      const std::string_view n = ident();
      if (n.empty()) {
        return false;
      }
      current.classes.push_back(intern(n));
      have = true;
    } else if (c == '#') {
      ++i;
      const std::string_view n = ident();
      if (n.empty()) {
        return false;
      }
      current.name = intern(n);
      have = true;
    } else if (c == ':') {
      ++i;
      const std::string_view n = ident();
      std::uint8_t bit = 0;
      if (n == "hover") {
        bit = kHover;
      } else if (n == "active") {
        bit = kActive;
      } else if (n == "focus") {
        bit = kFocus;
      } else if (n == "checked") {
        bit = kChecked;
      } else if (n == "selected") {
        bit = kSelected;
      } else if (n == "disabled") {
        bit = kDisabled;
        uses_disabled_ = true;
      } else {
        return false;
      }
      current.states = static_cast<std::uint8_t>(current.states | bit);
      have = true;
    } else if (std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_') {
      const std::string_view n = ident();
      current.type = intern(n);
      have = true;
    } else {
      return false;
    }
  }
  flush();
  if (rule.parts.empty() || rule.comb.size() + 1 != rule.parts.size()) {
    return false;
  }
  std::uint32_t ids = 0;
  std::uint32_t cls = 0;
  std::uint32_t types = 0;
  for (const Compound& p : rule.parts) {
    ids += p.name != 0 ? 1U : 0U;
    cls += static_cast<std::uint32_t>(p.classes.size());
    for (std::uint8_t b = p.states; b != 0; b &= static_cast<std::uint8_t>(b - 1)) {
      ++cls;
    }
    types += p.type != 0 ? 1U : 0U;
  }
  rule.spec = (std::min(ids, 255U) << 16U) | (std::min(cls, 255U) << 8U) | std::min(types, 255U);
  return true;
}

void Engine::add_rule(Rule&& rule) {
  const auto index = static_cast<std::uint32_t>(rules_.size());
  const Compound& subject = rule.parts.back();
  if (rule.parts.size() > 1) {
    for (std::size_t i = 0; i + 1 < rule.parts.size(); ++i) {
      has_combinators_ = true;
    }
  }
  if (subject.name != 0) {
    by_name_[subject.name].push_back(index);
  } else if (!subject.classes.empty()) {
    by_class_[subject.classes.front()].push_back(index);
  } else if (subject.type != 0) {
    by_type_[subject.type].push_back(index);
  } else {
    universal_.push_back(index);
  }
  rules_.push_back(std::move(rule));
}

bool Engine::parse_rule_block(std::string_view selectors, std::string_view body,
                              std::string* error) {
  std::vector<Decl> decls;
  for (const std::string_view decl : split_top(body, ';')) {
    const std::size_t colon = decl.find(':');
    if (colon == std::string_view::npos) {
      if (error != nullptr) {
        *error = "bad declaration: " + std::string(decl);
      }
      return false;
    }
    const std::string_view name = trim(decl.substr(0, colon));
    if (!parse_declaration(name, decl.substr(colon + 1), decls)) {
      if (error != nullptr) {
        *error = "unsupported or malformed declaration: " + std::string(decl);
      }
      return false;
    }
  }
  for (const std::string_view sel : split_top(selectors, ',')) {
    Rule rule;
    if (!parse_selector(sel, rule)) {
      if (error != nullptr) {
        *error = "bad selector: " + std::string(sel);
      }
      return false;
    }
    rule.order = static_cast<std::uint32_t>(rules_.size());
    rule.decls = decls;
    add_rule(std::move(rule));
  }
  return true;
}

bool Engine::load(std::string_view css, std::string* error) {
  std::string clean;
  clean.reserve(css.size());
  for (std::size_t i = 0; i < css.size(); ++i) {
    if (css[i] == '/' && i + 1 < css.size() && css[i + 1] == '*') {
      const std::size_t end = css.find("*/", i + 2);
      i = end == std::string_view::npos ? css.size() : end + 1;
    } else {
      clean += css[i];
    }
  }
  bool ok = true;
  std::size_t pos = 0;
  while (pos < clean.size()) {
    const std::size_t open = clean.find('{', pos);
    if (open == std::string::npos) {
      break;
    }
    const std::size_t close = clean.find('}', open);
    if (close == std::string::npos) {
      if (error != nullptr) {
        *error = "unterminated rule block";
      }
      return false;
    }
    std::string err;
    if (!parse_rule_block(trim(std::string_view(clean).substr(pos, open - pos)),
                          std::string_view(clean).substr(open + 1, close - open - 1), &err)) {
      if (error != nullptr && ok) {
        *error = err;
      }
      ok = false;  // skip this rule, keep going (like CSS)
    }
    pos = close + 1;
  }
  return ok;
}

void Engine::clear_rules() {
  rules_.clear();
  by_name_.clear();
  by_class_.clear();
  by_type_.clear();
  universal_.clear();
  has_combinators_ = false;
  uses_disabled_ = false;
}

// --- matching ---------------------------------------------------------------

bool Engine::match_compound(const Compound& c, NodeId id, std::uint8_t state) const {
  const NodeInfo* n = find(id);
  const std::uint32_t type = n != nullptr ? n->type : 0;
  const std::uint32_t name = n != nullptr ? n->name : 0;
  if ((c.type != 0 && c.type != type) || (c.name != 0 && c.name != name) ||
      (c.states & ~state) != 0) {
    return false;
  }
  for (const std::uint32_t cls : c.classes) {
    if (n == nullptr || std::find(n->classes.begin(), n->classes.end(), cls) == n->classes.end()) {
      return false;
    }
  }
  return true;
}

bool Engine::match_from(const Rule& r, std::size_t idx, NodeId id, std::uint8_t state) {
  if (!match_compound(r.parts[idx], id, state)) {
    return false;
  }
  if (idx == 0) {
    return true;
  }
  NodeId anc = host_->parent(id);
  if (anc == id) {
    return false;
  }
  while (true) {
    const NodeInfo* a = find(anc);
    std::uint8_t astate = a != nullptr ? a->state : 0;
    if (uses_disabled_ && host_->disabled(anc)) {
      astate = static_cast<std::uint8_t>(astate | kDisabled);
    }
    if (match_from(r, idx - 1, anc, astate)) {
      return true;
    }
    if (r.comb[idx - 1] == 1) {
      return false;
    }
    const NodeId next = host_->parent(anc);
    if (next == anc) {
      return false;
    }
    anc = next;
  }
}

std::optional<Resolved> Engine::resolve(const Decl& d) const {
  Resolved r;
  r.prop = d.prop;
  r.extra = d.extra;
  switch (d.kind) {
    case Decl::Kind::kValue:
      r.value = d.value;
      return r;
    case Decl::Kind::kTokenColor: {
      const std::optional<Color> c = host_->token_color(d.token);
      if (!c.has_value()) {
        return std::nullopt;
      }
      r.value = PropValue::color(*c);
      return r;
    }
    case Decl::Kind::kTokenInt: {
      const std::optional<int> v = host_->token_int(d.token);
      if (!v.has_value()) {
        return std::nullopt;
      }
      r.value = is_length_prop(d.prop) ? PropValue::length(static_cast<float>(*v))
                                       : PropValue::number(static_cast<float>(*v));
      return r;
    }
    case Decl::Kind::kShadow:
      r.kind = d.kind;
      if (d.token != 0 && d.extra != nullptr) {
        const std::optional<Color> c = host_->token_color(d.token);
        if (!c.has_value()) {
          return std::nullopt;
        }
        auto copy = std::make_shared<Extra>(*d.extra);
        copy->shadow.color = *c;
        r.extra = copy;
      }
      return r;
    case Decl::Kind::kText:
      r.kind = d.kind;
      return r;
  }
  return std::nullopt;
}

void Engine::restyle_node(NodeId id) {
  ++stats_.restyled;
  NodeInfo& n = info(id);
  std::uint8_t state = n.state;
  if (uses_disabled_ && host_->disabled(id)) {
    state = static_cast<std::uint8_t>(state | kDisabled);
  }
  struct Best {
    std::uint64_t key = 0;
    const Decl* decl = nullptr;
  };
  static thread_local std::array<Best, 128> best{};
  static thread_local std::vector<std::uint16_t> touched;
  touched.clear();
  const auto visit = [&](const std::vector<std::uint32_t>& bucket) {
    for (const std::uint32_t ri : bucket) {
      const Rule& r = rules_[ri];
      ++stats_.rules_tested;
      if (!match_from(r, r.parts.size() - 1, id, state)) {
        continue;
      }
      const std::uint64_t key = (static_cast<std::uint64_t>(r.spec) << 32U) | (r.order + 1U);
      for (const Decl& d : r.decls) {
        if (d.prop >= best.size()) {
          continue;
        }
        Best& b = best[d.prop];
        if (b.decl == nullptr) {
          touched.push_back(d.prop);
        }
        if (key >= b.key || b.decl == nullptr) {
          b.key = key;
          b.decl = &d;
        }
      }
    }
  };
  if (n.name != 0) {
    if (const auto it = by_name_.find(n.name); it != by_name_.end()) {
      visit(it->second);
    }
  }
  for (const std::uint32_t c : n.classes) {
    if (const auto it = by_class_.find(c); it != by_class_.end()) {
      visit(it->second);
    }
  }
  if (n.type != 0) {
    if (const auto it = by_type_.find(n.type); it != by_type_.end()) {
      visit(it->second);
    }
  }
  visit(universal_);

  std::vector<Resolved> next;
  next.reserve(touched.size() + 2);
  for (const std::uint16_t prop : touched) {
    if (const std::optional<Resolved> r = resolve(*best[prop].decl)) {
      next.push_back(*r);
    }
    best[prop] = Best{};
  }
  // Inheritance: text props nobody declared come from the parent.
  const NodeId parent = host_->parent(id);
  if (parent != id) {
    if (const NodeInfo* p = find(parent)) {
      for (const std::uint16_t prop : kInheritedProps) {
        const bool have = std::any_of(next.begin(), next.end(),
                                      [&](const Resolved& r) { return r.prop == prop; });
        if (have) {
          continue;
        }
        for (const Resolved& pr : p->applied) {
          if (pr.prop == prop) {
            next.push_back(pr);
            break;
          }
        }
      }
    }
  }
  std::sort(next.begin(), next.end(),
            [](const Resolved& a, const Resolved& b) { return a.prop < b.prop; });

  // Diff against what this node already has and write only the changes.
  NodeInfo& self = info(id);  // (re-fetch: host callbacks never resize infos_, but be safe)
  bool inherited_changed = false;
  const auto is_inline = [&](std::uint16_t prop) {
    return std::find(self.inline_props.begin(), self.inline_props.end(), prop) !=
           self.inline_props.end();
  };
  std::size_t oi = 0;
  for (const Resolved& r : next) {
    while (oi < self.applied.size() && self.applied[oi].prop < r.prop) {
      const Resolved init = initial_value(self.applied[oi].prop);
      if (!is_inline(init.prop)) {
        host_->write(id, init);
        ++stats_.writes;
      }
      inherited_changed = inherited_changed || inherited(init.prop);
      ++oi;
    }
    const bool existed = oi < self.applied.size() && self.applied[oi].prop == r.prop;
    if (!existed || !self.applied[oi].same(r)) {
      if (!is_inline(r.prop)) {
        host_->write(id, r);
        ++stats_.writes;
      }
      inherited_changed = inherited_changed || inherited(r.prop);
    }
    if (existed) {
      ++oi;
    }
  }
  for (; oi < self.applied.size(); ++oi) {
    const Resolved init = initial_value(self.applied[oi].prop);
    if (!is_inline(init.prop)) {
      host_->write(id, init);
      ++stats_.writes;
    }
    inherited_changed = inherited_changed || inherited(init.prop);
  }
  self.applied = std::move(next);
  if (inherited_changed && !bulk_) {
    for (const NodeId child : host_->children(id)) {
      queue(info(child), child);
    }
  }
}

void Engine::flush() {
  // Parents before children where the queue allows; a child that was restyled
  // before its parent changed an inherited prop is re-queued by the parent.
  std::size_t i = 0;
  while (i < dirty_.size()) {
    const NodeId id = dirty_[i++];
    if (!host_->alive(id)) {
      continue;
    }
    NodeInfo& n = info(id);
    n.queued = false;
    restyle_node(id);
  }
  dirty_.clear();
}

void Engine::restyle_all(NodeId root) {
  dirty_.clear();
  for (NodeInfo& n : infos_) {
    n.queued = false;
  }
  bulk_ = true;
  std::vector<NodeId> stack{root};
  while (!stack.empty()) {
    const NodeId id = stack.back();
    stack.pop_back();
    restyle_node(id);
    for (const NodeId child : host_->children(id)) {
      stack.push_back(child);
    }
  }
  bulk_ = false;
}

}  // namespace dg::style
