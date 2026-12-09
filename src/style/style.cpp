#include "style/style.h"

#include <cstdio>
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
  if (t == "currentColor" || t == "currentcolor") {
    Decl d;
    d.prop = prop;
    d.kind = Decl::Kind::kCurrentColor;
    out.push_back(d);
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

// Text properties a child inherits when no rule declares them.
bool inherited(std::uint16_t prop) {
  return prop == DG_PROP_TEXT_COLOR || prop == DG_PROP_FONT_SIZE ||
         prop == DG_PROP_FONT_WEIGHT || prop == DG_PROP_FONT_FAMILY ||
         prop == DG_PROP_TEXT_ALIGN;
}
constexpr std::uint16_t kInheritedProps[] = {DG_PROP_TEXT_COLOR, DG_PROP_FONT_SIZE,
                                             DG_PROP_FONT_WEIGHT, DG_PROP_FONT_FAMILY,
                                             DG_PROP_TEXT_ALIGN};

// Write order: flex-direction first, because justify / align / gap are only
// accepted on a node that is already a container, which a direction write makes.
std::uint32_t write_key(std::uint16_t prop) {
  return prop == DG_PROP_DIRECTION ? 0U : static_cast<std::uint32_t>(prop) + 1U;
}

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
      {
        auto e = std::make_shared<Extra>();
        e->shadow_none = true;
        r.extra = e;
      }
      break;
    case DG_PROP_BACKGROUND_GRADIENT:
      r.kind = Decl::Kind::kGradient;
      {
        auto e = std::make_shared<Extra>();
        e->gradient_none = true;
        r.extra = e;
      }
      break;
    case DG_PROP_FONT_FAMILY:
    case kTransitionProp:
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
         extra->gradient == o.extra->gradient && extra->gradient_none == o.extra->gradient_none &&
         extra->text == o.extra->text;
}

// `transition: background 100ms ease, opacity .2s` -> one kText decl.
static bool parse_transition(std::string_view value, std::vector<Decl>& out) {
  struct Name { const char* css; std::uint16_t props[4]; int n; };
  static const Name kNames[] = {
      {"background", {DG_PROP_BACKGROUND_COLOR}, 1}, {"background-color", {DG_PROP_BACKGROUND_COLOR}, 1},
      {"color", {DG_PROP_TEXT_COLOR}, 1}, {"border-color", {DG_PROP_BORDER_COLOR}, 1},
      {"icon-color", {DG_PROP_IMAGE_TINT}, 1}, {"image-tint", {DG_PROP_IMAGE_TINT}, 1},
      {"opacity", {DG_PROP_OPACITY}, 1}, {"width", {DG_PROP_WIDTH}, 1},
      {"height", {DG_PROP_HEIGHT}, 1}, {"gap", {DG_PROP_GAP}, 1},
      {"font-size", {DG_PROP_FONT_SIZE}, 1},
      {"padding", {DG_PROP_PADDING_T, DG_PROP_PADDING_R, DG_PROP_PADDING_B, DG_PROP_PADDING_L}, 4},
      {"margin", {DG_PROP_MARGIN_T, DG_PROP_MARGIN_R, DG_PROP_MARGIN_B, DG_PROP_MARGIN_L}, 4},
      {"border-width", {DG_PROP_BORDER_WIDTH_T, DG_PROP_BORDER_WIDTH_R, DG_PROP_BORDER_WIDTH_B, DG_PROP_BORDER_WIDTH_L}, 4},
      {"border-radius", {DG_PROP_BORDER_RADIUS_TL, DG_PROP_BORDER_RADIUS_TR, DG_PROP_BORDER_RADIUS_BR, DG_PROP_BORDER_RADIUS_BL}, 4},
  };
  std::string text;
  if (trim(value) == "none") {
    auto extra = std::make_shared<Extra>();
    Decl d;
    d.prop = kTransitionProp;
    d.kind = Decl::Kind::kText;
    d.extra = extra;
    out.push_back(d);
    return true;
  }
  for (const std::string_view item : split_top(value, ',')) {
    const auto words = split_top(item, 0, true);
    if (words.size() < 2 || words.size() > 3) {
      return false;
    }
    const Name* found = nullptr;
    for (const Name& nm : kNames) {
      if (words[0] == nm.css) {
        found = &nm;
      }
    }
    if (found == nullptr) {
      return false;
    }
    std::string w(words[1]);
    char* end = nullptr;
    const double num = std::strtod(w.c_str(), &end);
    if (end == w.c_str() || num < 0) {
      return false;
    }
    const std::string unit(end);
    int ms = 0;
    if (unit == "ms") {
      ms = static_cast<int>(num);
    } else if (unit == "s") {
      ms = static_cast<int>(num * 1000.0);
    } else {
      return false;
    }
    int curve = 4;  // ease
    if (words.size() == 3) {
      const std::string_view c = words[2];
      if (c == "linear") curve = 1;
      else if (c == "ease-in") curve = 2;
      else if (c == "ease-out") curve = 3;
      else if (c == "ease" || c == "ease-in-out") curve = 4;
      else return false;
    }
    for (int i = 0; i < found->n; ++i) {
      text += std::to_string(found->props[i]) + ":" + std::to_string(ms) + ":" +
              std::to_string(curve) + ";";
    }
  }
  if (text.empty()) {
    return false;
  }
  auto extra = std::make_shared<Extra>();
  extra->text = text;
  Decl d;
  d.prop = kTransitionProp;
  d.kind = Decl::Kind::kText;
  d.extra = extra;
  out.push_back(d);
  return true;
}

// `linear-gradient(<angle>|to <side>[ <side>], <color> [<pct>], ...)` -> one kGradient decl.
// CSS angles (0deg = to top, clockwise) map onto the render angle (0 = to right).
static bool parse_linear_gradient(std::uint16_t prop, std::string_view value, std::vector<Decl>& out) {
  if (!value.starts_with("linear-gradient(") || value.back() != ')') {
    return false;
  }
  const auto args = split_top(value.substr(16, value.size() - 17), ',');
  if (args.size() < 3) {
    return false;
  }
  float css_deg = 180.0F;  // default: to bottom
  std::size_t first_stop = 0;
  {
    const std::string_view a = args[0];
    std::string_view unit;
    float f = 0;
    if (a.starts_with("to ")) {
      bool top = false;
      bool bottom = false;
      bool left = false;
      bool right = false;
      for (const std::string_view w : split_top(a.substr(3), 0, true)) {
        top = top || w == "top";
        bottom = bottom || w == "bottom";
        left = left || w == "left";
        right = right || w == "right";
      }
      if (!(top || bottom || left || right)) {
        return false;
      }
      const float x = right ? 1.0F : (left ? -1.0F : 0.0F);
      const float y = bottom ? 1.0F : (top ? -1.0F : 0.0F);
      css_deg = std::atan2(x, -y) * 57.29577951F;
      first_stop = 1;
    } else if (parse_float(a, f, &unit) && (unit == "deg" || unit == "turn")) {
      css_deg = unit == "turn" ? f * 360.0F : f;
      first_stop = 1;
    }
  }
  auto extra = std::make_shared<Extra>();
  extra->gradient.angle_deg = std::fmod(css_deg - 90.0F, 360.0F);
  std::vector<float> pos;
  for (std::size_t i = first_stop; i < args.size(); ++i) {
    const auto parts = split_top(args[i], 0, true);
    if (parts.empty() || parts.size() > 2) {
      return false;
    }
    Color c;
    std::uint16_t token = 0;
    if (const auto t = parse_var(parts[0])) {
      token = *t;
    } else if (!parse_literal_color(parts[0], c)) {
      return false;
    }
    float p = -1.0F;
    if (parts.size() == 2) {
      std::string_view unit;
      if (!parse_float(parts[1], p, &unit) || unit != "%") {
        return false;
      }
      p = std::clamp(p / 100.0F, 0.0F, 1.0F);
    }
    extra->gradient.stops.push_back({0.0F, c});
    extra->stop_tokens.push_back(token);
    pos.push_back(p);
  }
  const std::size_t n = pos.size();
  if (n < 2 || n > 32) {
    return false;
  }
  if (pos.front() < 0.0F) {
    pos.front() = 0.0F;
  }
  if (pos.back() < 0.0F) {
    pos.back() = 1.0F;
  }
  for (std::size_t i = 1; i + 1 < n; ++i) {  // unpositioned stops: spread evenly between known neighbours
    if (pos[i] >= 0.0F) {
      continue;
    }
    std::size_t j = i;
    while (pos[j] < 0.0F) {
      ++j;
    }
    const float a = pos[i - 1];
    const float step = (pos[j] - a) / static_cast<float>(j - i + 1);
    for (std::size_t k = i; k < j; ++k) {
      pos[k] = a + step * static_cast<float>(k - i + 1);
    }
  }
  float prev = -1.0F;
  for (std::size_t i = 0; i < n; ++i) {  // strictly increasing (hard stops get a hair of width)
    pos[i] = std::max(pos[i], prev + 0.0001F);
    prev = pos[i];
  }
  if (prev > 1.0F) {  // overflowed past 1: squeeze back
    const float scale = 1.0F / prev;
    for (float& v : pos) {
      v *= scale;
    }
  }
  for (std::size_t i = 0; i < n; ++i) {
    extra->gradient.stops[i].offset = pos[i];
  }
  Decl d;
  d.prop = prop;
  d.kind = Decl::Kind::kGradient;
  d.extra = extra;
  out.push_back(d);
  return true;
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
  if ((name == "background" && value.starts_with("linear-gradient(")) || name == "background-image") {
    if (value == "none") {
      Decl d;
      d.prop = DG_PROP_BACKGROUND_GRADIENT;
      d.kind = Decl::Kind::kGradient;
      auto none = std::make_shared<Extra>();
      none->gradient_none = true;
      d.extra = none;
      out.push_back(d);
      ok = true;
    } else {
      ok = parse_linear_gradient(DG_PROP_BACKGROUND_GRADIENT, value, out);
    }
  } else if (name == "image-blur") {
    ok = one(DG_PROP_IMAGE_BLUR, false);
  } else if (name == "background" || name == "background-color") {
    ok = one(DG_PROP_BACKGROUND_COLOR, true);
  } else if (name == "color") {
    ok = one(DG_PROP_TEXT_COLOR, true);
  } else if (name == "border-color") {
    ok = one(DG_PROP_BORDER_COLOR, true);
  } else if (name == "image-tint" || name == "icon-color") {
    ok = one(DG_PROP_IMAGE_TINT, true);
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
  } else if (name == "transition") {
    ok = parse_transition(value, out);
  } else if (name == "font-family") {
    Decl d;
    d.prop = DG_PROP_FONT_FAMILY;
    d.kind = Decl::Kind::kText;
    if (const auto token = parse_var(trim(value))) {
      d.kind = Decl::Kind::kTokenText;
      d.token = *token;
    } else {
      // The whole candidate list ("A", B, sans-serif): the catalog uses the
      // first family that exists (and warns once if none does).
      auto extra = std::make_shared<Extra>();
      extra->text = std::string(trim(value));
      d.extra = extra;
    }
    out.push_back(d);
    ok = true;
  } else if (name == "text-align") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_TEXT_ALIGN, tokens[0],
                   {{"left", 0}, {"start", 0}, {"center", 1}, {"right", 2}, {"end", 2}}, out);
  } else if (name == "text-overflow") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_TEXT_OVERFLOW, tokens[0], {{"clip", 0}, {"ellipsis", 1}}, out);
  } else if (name == "word-break") {
    ok = tokens.size() == 1 &&
         push_enum(DG_PROP_WORD_BREAK, tokens[0], {{"normal", 0}, {"break-all", 1}}, out);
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

void Engine::queue(NodeInfo& n, NodeId id, bool rematch) {
  n.rematch = n.rematch || rematch;
  if (!n.queued) {
    n.queued = true;
    dirty_.push_back(id);
  }
}

void Engine::invalidate(NodeId id) { queue(info(id), id, false); }

void Engine::invalidate_subtree(NodeId id, bool rematch) {
  std::vector<NodeId> stack{id};
  while (!stack.empty()) {
    const NodeId cur = stack.back();
    stack.pop_back();
    queue(info(cur), cur, rematch);  // default: disabled flag / inherited values: re-pick only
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
    invalidate_subtree(id, true);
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
  has_combinators_ ? invalidate_subtree(id, true) : queue(n, id);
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
  has_combinators_ ? invalidate_subtree(id, true) : queue(n, id);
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
  has_combinators_ ? invalidate_subtree(id, true) : queue(n, id);
}


namespace {
// State bit <-> slot.
std::uint8_t slot_of_bit(std::uint8_t bit) {
  switch (bit) {
    case kHover: return kSlotHover;
    case kActive: return kSlotActive;
    case kFocus: return kSlotFocus;
    case kFocusVisible: return kSlotFocusVisible;
    case kFocusWithin: return kSlotFocusWithin;
    case kChecked: return kSlotChecked;
    case kSelected: return kSlotSelected;
    default: return kSlotDisabled;
  }
}
std::uint8_t state_bit_of_slot(std::uint8_t slot) {
  switch (slot) {
    case kSlotHover: return kHover;
    case kSlotActive: return kActive;
    case kSlotFocus: return kFocus;
    case kSlotFocusVisible: return kFocusVisible;
    case kSlotFocusWithin: return kFocusWithin;
    case kSlotChecked: return kChecked;
    case kSlotSelected: return kSelected;
    default: return kDisabled;
  }
}
}  // namespace

void Engine::set_state(NodeId id, std::uint8_t bit, bool on) {
  NodeInfo& n = info(id);
  const std::uint8_t next = on ? static_cast<std::uint8_t>(n.state | bit)
                               : static_cast<std::uint8_t>(n.state & ~bit);
  if (next == n.state) {
    return;
  }
  n.state = next;
  if (bit == kFocus && focus_within_used_) {
    // :focus-within follows the focused node up the tree (only when a rule uses it).
    for (NodeId a = id;;) {
      set_state(a, kFocusWithin, on);
      const NodeId up = host_->parent(a);
      if (up == a) {
        break;
      }
      a = up;
    }
  }
  // No rule matching: only a node with a slot for this state re-picks.
  if ((n.slot_mask & (1U << slot_of_bit(bit))) != 0) {
    queue(n, id, false);
  }
  // Rules like `.btn:hover .icon`: only the descendants some such rule can
  // select as its subject are re-matched; the re-pick writes only real changes.
  if ((anc_state_mask_ & bit) != 0) {
    // Only rules whose ancestor compound (the one testing this state) matches `id`
    // by type/name/classes can be affected by this change.
    std::vector<std::uint32_t> relevant;
    for (const std::uint32_t ri : anc_rules_) {
      const Rule& r = rules_[ri];
      for (std::size_t i = 0; i + 1 < r.parts.size(); ++i) {
        if ((r.parts[i].state_bit & bit) != 0 && match_compound(r.parts[i], id, false)) {
          relevant.push_back(ri);
          break;
        }
      }
    }
    if (!relevant.empty()) {
      std::vector<NodeId> stack = host_->children(id);
      while (!stack.empty()) {
        const NodeId cur = stack.back();
        stack.pop_back();
        for (const std::uint32_t ri : relevant) {
          if (match_compound(rules_[ri].parts.back(), cur)) {
            queue(info(cur), cur, true);
            break;
          }
        }
        for (const NodeId child : host_->children(cur)) {
          stack.push_back(child);
        }
      }
    }
  }
  // Composed parts (Slider's thumb, a Checkbox indicator) follow their owner's
  // state, so `Slider .thumb:hover` reads as the part's own hover slot.
  if (const auto part = find_interned("Part")) {
    for (const NodeId child : host_->children(id)) {
      const NodeInfo* c = find(child);
      if (c != nullptr && c->type == *part) {
        set_state(child, bit, on);
      }
    }
  }
}

void Engine::set_state_deep(NodeId id, std::uint8_t bit, bool on) {
  if (find(id) != nullptr) {
    // A control keeps its own :hover/:focus/:selected (pointer / focus driven):
    // a row's state must not turn the button inside it into a focused (ring) or
    // hovered one.
    if (host_->owns_state(id)) {
      return;
    }
    set_state(id, bit, on);
  }
  for (const NodeId child : host_->children(id)) {
    set_state_deep(child, bit, on);
  }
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

bool Engine::inline_eligible(std::uint16_t prop) {
  switch (prop) {
    case DG_PROP_BACKGROUND_COLOR: case DG_PROP_TEXT_COLOR: case DG_PROP_BORDER_COLOR:
    case DG_PROP_BORDER_WIDTH_T: case DG_PROP_BORDER_WIDTH_R: case DG_PROP_BORDER_WIDTH_B:
    case DG_PROP_BORDER_WIDTH_L: case DG_PROP_BORDER_RADIUS_TL: case DG_PROP_BORDER_RADIUS_TR:
    case DG_PROP_BORDER_RADIUS_BR: case DG_PROP_BORDER_RADIUS_BL: case DG_PROP_PADDING_T:
    case DG_PROP_PADDING_R: case DG_PROP_PADDING_B: case DG_PROP_PADDING_L:
    case DG_PROP_MARGIN_T: case DG_PROP_MARGIN_R: case DG_PROP_MARGIN_B: case DG_PROP_MARGIN_L:
    case DG_PROP_GAP: case DG_PROP_OPACITY: case DG_PROP_WIDTH: case DG_PROP_HEIGHT:
    case DG_PROP_MIN_WIDTH: case DG_PROP_MAX_WIDTH: case DG_PROP_MIN_HEIGHT:
    case DG_PROP_MAX_HEIGHT: case DG_PROP_GROW: case DG_PROP_SHRINK: case DG_PROP_BASIS:
    case DG_PROP_FONT_SIZE: case DG_PROP_FONT_WEIGHT: case DG_PROP_TEXT_ALIGN:
    case DG_PROP_DIRECTION: case DG_PROP_JUSTIFY: case DG_PROP_ALIGN: case DG_PROP_ALIGN_SELF:
    case DG_PROP_CURSOR: case DG_PROP_IMAGE_BLUR:
      return true;
    default:
      return false;
  }
}

PropType Engine::value_type(std::uint16_t prop) { return initial_value(prop).value.type(); }

namespace {
constexpr std::uint64_t kInlineKey = 3ULL << 56U;  // above every layer
template <class V>
void upsert(V& v, typename V::value_type e) {
  const auto it = std::find_if(v.begin(), v.end(), [&](const auto& x) {
    return x.prop == e.prop && x.slot == e.slot;
  });
  if (it != v.end()) {
    *it = std::move(e);
  } else {
    v.push_back(std::move(e));
  }
}
}  // namespace

void Engine::set_inline(NodeId id, Slot slot, const Resolved& value, bool written) {
  NodeInfo& n = info(id);
  upsert(n.inl, NodeInfo::Entry{value.prop, slot, kInlineKey, nullptr, value});
  merge(n);
  apply(id, written ? &value : nullptr);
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
      std::uint8_t slot = 0;
      if (n == "hover") {
        slot = kSlotHover;
      } else if (n == "active") {
        slot = kSlotActive;
      } else if (n == "focus-visible") {
        slot = kSlotFocusVisible;
      } else if (n == "focus-within") {
        slot = kSlotFocusWithin;
      } else if (n == "focus") {
        slot = kSlotFocus;
      } else if (n == "checked") {
        slot = kSlotChecked;
      } else if (n == "selected") {
        slot = kSlotSelected;
      } else if (n == "disabled") {
        slot = kSlotDisabled;
      } else {
        return false;
      }
      // One pseudo per compound. On the last compound it selects the target slot;
      // on an ancestor compound it is matched against that node's own state.
      if (current.state_bit != 0) {
        return false;
      }
      current.state_bit = state_bit_of_slot(slot);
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
  {
    Compound& last = rule.parts.back();
    if (last.state_bit != 0) {
      rule.slot = slot_of_bit(last.state_bit);
      last.state_bit = 0;
    }
    for (const Compound& p : rule.parts) {
      if (p.state_bit == kDisabled) {
        return false;  // an ancestor's :disabled is not tracked per rule (use the node's own)
      }
    }
  }
  std::uint32_t ids = 0;
  std::uint32_t cls = 0;
  std::uint32_t types = 0;
  for (const Compound& p : rule.parts) {
    ids += p.name != 0 ? 1U : 0U;
    cls += static_cast<std::uint32_t>(p.classes.size());
    types += p.type != 0 ? 1U : 0U;
  }
  cls += rule.slot != kSlotNormal ? 1U : 0U;
  for (const Compound& p : rule.parts) {
    cls += p.state_bit != 0 ? 1U : 0U;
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
  for (std::size_t i = 0; i + 1 < rule.parts.size(); ++i) {
    if (rule.parts[i].state_bit != 0) {
      anc_state_mask_ = static_cast<std::uint8_t>(anc_state_mask_ | rule.parts[i].state_bit);
      anc_rules_.push_back(index);
    }
  }
  bool uses_within = rule.slot == kSlotFocusWithin;
  for (const Compound& part : rule.parts) {
    uses_within = uses_within || part.state_bit == kFocusWithin;
  }
  if (uses_within && !focus_within_used_) {
    focus_within_used_ = true;
    for (std::size_t i = 0; i < infos_.size(); ++i) {  // catch up with the focus that already exists
      if (infos_[i].used && (infos_[i].state & kFocus) != 0) {
        for (NodeId a = infos_[i].id;; ) {
          set_state(a, kFocusWithin, true);
          const NodeId up = host_->parent(a);
          if (up == a) {
            break;
          }
          a = up;
        }
      }
    }
  }
  rules_.push_back(std::move(rule));
}

void Engine::clear_layer(Layer layer) {
  std::vector<Rule> keep;
  for (Rule& r : rules_) {
    if (r.layer != static_cast<std::uint8_t>(layer)) {
      keep.push_back(std::move(r));
    }
  }
  rules_.clear();
  by_name_.clear();
  by_class_.clear();
  by_type_.clear();
  universal_.clear();
  has_combinators_ = false;
  anc_state_mask_ = 0;
  anc_rules_.clear();
  for (Rule& r : keep) {
    r.order = static_cast<std::uint32_t>(rules_.size());
    add_rule(std::move(r));
  }
}

void Engine::warn(int line, const std::string& msg) {
  std::string m = (sheet_name_.empty() ? std::string("<stylesheet>") : sheet_name_) + ":" +
                  std::to_string(line) + ": " + msg;
  if (has_warn_) {
    if (warn_) {
      warn_(m);
    }
  } else {
    std::fprintf(stderr, "[dg style] warning: %s\n", m.c_str());
  }
}

bool Engine::parse_rule_block(std::string_view selectors, std::string_view body,
                              std::string* error, Layer layer, int line) {
  std::vector<Decl> decls;
  bool ok = true;
  const auto fail = [&](int ln, const std::string& msg) {
    warn(ln, msg);
    if (error != nullptr && error->empty()) {
      *error = msg;
    }
    ok = false;
  };
  const auto nl = [](std::string_view v) {
    return static_cast<int>(std::count(v.begin(), v.end(), '\n'));
  };
  const char* base = body.data();
  for (const std::string_view decl : split_top(body, ';')) {
    const std::string_view td = trim(decl);
    if (td.empty()) {
      continue;
    }
    const int ln = line + nl(std::string_view(base, static_cast<std::size_t>(td.data() - base)));
    const std::size_t colon = decl.find(':');
    if (colon == std::string_view::npos) {
      fail(ln, "malformed declaration (no ':'), dropped: " + std::string(td));
      continue;
    }
    const std::string_view name = trim(decl.substr(0, colon));
    if (!parse_declaration(name, decl.substr(colon + 1), decls)) {
      fail(ln, "unsupported or malformed declaration '" + std::string(name) +
                   "' dropped: " + std::string(td));
    }
  }
  for (const std::string_view sel : split_top(selectors, ',')) {
    Rule rule;
    if (!parse_selector(sel, rule)) {
      fail(line, "unsupported selector dropped (only type/.class/#name/*, descendant and '>' "
                 "combinators, and one :hover/:active/:focus/:focus-visible/:checked/:selected "
                 "per compound; :disabled only on the last): " + std::string(trim(sel)));
      continue;
    }
    if (decls.empty()) {
      continue;  // every declaration was dropped (already warned)
    }
    rule.order = static_cast<std::uint32_t>(rules_.size());
    rule.layer = layer;
    rule.decls = decls;
    add_rule(std::move(rule));
  }
  return ok;
}

bool Engine::load(std::string_view css, std::string* error, Layer layer,
                  std::string_view sheet_name) {
  sheet_name_ = std::string(sheet_name);
  std::string clean;
  clean.reserve(css.size());
  for (std::size_t i = 0; i < css.size(); ++i) {
    if (css[i] == '/' && i + 1 < css.size() && css[i + 1] == '*') {
      const std::size_t end = css.find("*/", i + 2);
      const std::size_t stop = end == std::string_view::npos ? css.size() : end + 2;
      for (std::size_t k = i; k < stop; ++k) {
        if (css[k] == '\n') {
          clean += '\n';
        }
      }
      i = stop - 1;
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
      warn(1 + static_cast<int>(std::count(clean.begin(), clean.begin() + static_cast<std::ptrdiff_t>(open), '\n')),
           "unterminated rule block");
      if (error != nullptr) {
        *error = "unterminated rule block";
      }
      return false;
    }
    std::size_t first = pos;
    while (first < open && std::isspace(static_cast<unsigned char>(clean[first])) != 0) {
      ++first;
    }
    const int line = 1 + static_cast<int>(std::count(
                             clean.begin(), clean.begin() + static_cast<std::ptrdiff_t>(first), '\n'));
    std::string err;
    if (!parse_rule_block(trim(std::string_view(clean).substr(pos, open - pos)),
                          std::string_view(clean).substr(open + 1, close - open - 1), &err, layer,
                          line)) {
      if (error != nullptr && ok) {
        *error = err;
      }
      ok = false;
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
}

// --- matching ---------------------------------------------------------------

bool Engine::match_compound(const Compound& c, NodeId id, bool with_state) const {
  const NodeInfo* n = find(id);
  const std::uint32_t type = n != nullptr ? n->type : 0;
  const std::uint32_t name = n != nullptr ? n->name : 0;
  if ((c.type != 0 && c.type != type) || (c.name != 0 && c.name != name)) {
    return false;
  }
  for (const std::uint32_t cls : c.classes) {
    if (n == nullptr || std::find(n->classes.begin(), n->classes.end(), cls) == n->classes.end()) {
      return false;
    }
  }
  if (with_state && c.state_bit != 0 && (n == nullptr || (n->state & c.state_bit) == 0)) {
    return false;
  }
  return true;
}

bool Engine::match_from(const Rule& r, std::size_t idx, NodeId id) {
  if (!match_compound(r.parts[idx], id)) {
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
    if (match_from(r, idx - 1, anc)) {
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
    case Decl::Kind::kTokenText: {
      const std::optional<std::string> text = host_->token_text(d.token);
      if (!text.has_value()) {
        return std::nullopt;
      }
      auto extra = std::make_shared<Extra>();
      extra->text = *text;
      r.kind = Decl::Kind::kText;
      r.extra = std::move(extra);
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
    case Decl::Kind::kGradient: {
      r.kind = d.kind;
      if (d.extra == nullptr || d.extra->gradient_none) {
        return r;
      }
      auto copy = std::make_shared<Extra>(*d.extra);
      for (std::size_t i = 0; i < copy->stop_tokens.size(); ++i) {
        if (copy->stop_tokens[i] != 0) {
          const std::optional<Color> c = host_->token_color(copy->stop_tokens[i]);
          if (!c.has_value()) {
            return std::nullopt;
          }
          copy->gradient.stops[i].color = *c;
        }
      }
      r.extra = copy;
      return r;
    }
    case Decl::Kind::kText:
    case Decl::Kind::kCurrentColor:  // filled in by apply() from the text colour
      r.kind = d.kind;
      return r;
  }
  return std::nullopt;
}

void Engine::restyle_node(NodeId id) {
  ++stats_.restyled;
  NodeInfo& n = info(id);
  struct Best {
    std::uint64_t key = 0;
    const Decl* decl = nullptr;
  };
  constexpr std::uint32_t kMaxProps = 128;
  constexpr std::uint32_t kSlots = kSlotCount;
  static thread_local std::array<Best, kMaxProps * kSlots> best{};
  static thread_local std::vector<std::uint32_t> touched;
  touched.clear();
  const auto visit = [&](const std::vector<std::uint32_t>& bucket) {
    for (const std::uint32_t ri : bucket) {
      const Rule& r = rules_[ri];
      ++stats_.rules_tested;
      if (!match_from(r, r.parts.size() - 1, id)) {
        continue;
      }
      const std::uint64_t key = (static_cast<std::uint64_t>(r.layer) << 56U) |
                                (static_cast<std::uint64_t>(r.spec) << 32U) | (r.order + 1U);
      for (const Decl& d : r.decls) {
        if (d.prop >= kMaxProps) {
          continue;
        }
        const std::uint32_t cell = static_cast<std::uint32_t>(d.prop) * kSlots + r.slot;
        Best& b = best[cell];
        if (b.decl == nullptr) {
          touched.push_back(cell);
        }
        if (b.decl == nullptr || key >= b.key) {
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

  n.matched = true;
  n.sheet.clear();
  for (const std::uint32_t cell : touched) {
    n.sheet.push_back({static_cast<std::uint16_t>(cell / kSlots),
                       static_cast<std::uint8_t>(cell % kSlots), best[cell].key, best[cell].decl,
                       Resolved{}});
    best[cell] = Best{};
  }
  merge(n);
  apply(id);
}

namespace {
std::uint8_t mix8(std::uint8_t a, std::uint8_t b, int pct) {
  return static_cast<std::uint8_t>((a * (100 - pct) + b * pct + 50) / 100);
}
}  // namespace

// sheet + inline (beats the sheet per slot) + derived hover/active.
void Engine::merge(NodeInfo& n) {
  std::sort(n.sheet.begin(), n.sheet.end(), [](const NodeInfo::Entry& x, const NodeInfo::Entry& y) {
    return x.prop != y.prop ? x.prop < y.prop : x.slot < y.slot;
  });
  // Common case (default sheet only, no inline): the sheet entries ARE the slots.
  n.merged = !n.inl.empty();
  for (const NodeInfo::Entry& e : n.sheet) {
    n.merged = n.merged || (e.slot == kSlotNormal && (e.key >> 56U) != kLayerDefault &&
                            (e.prop == DG_PROP_BACKGROUND_COLOR || e.prop == DG_PROP_BORDER_COLOR));
  }
  if (!n.merged) {
    n.slots.clear();
    n.slot_mask = 0;
    for (const NodeInfo::Entry& e : n.sheet) {
      n.slot_mask = static_cast<std::uint16_t>(n.slot_mask | ((1U << e.slot) & ~1U));
    }
    return;
  }
  n.slots.clear();
  for (const NodeInfo::Entry& e : n.sheet) {
    if (const std::optional<Resolved> r = resolve(*e.decl)) {  // theme tokens: now
      n.slots.push_back({e.prop, e.slot, e.key, nullptr, *r});
    }
  }
  for (const NodeInfo::Entry& e : n.inl) {
    upsert(n.slots, e);
  }
  const auto find_entry = [&](std::uint16_t prop, std::uint8_t slot) {
    return std::find_if(n.slots.begin(), n.slots.end(), [&](const NodeInfo::Entry& e) {
      return e.prop == prop && e.slot == slot;
    });
  };
  // Auto-derive: a caller (theme / app / inline) fill with only the DEFAULT
  // sheet's hover / active look would show the stock colours; derive them from
  // the caller's fill instead (lighten / darken amounts are theme tokens).
  for (const std::uint16_t prop : {static_cast<std::uint16_t>(DG_PROP_BACKGROUND_COLOR),
                                   static_cast<std::uint16_t>(DG_PROP_BORDER_COLOR)}) {
    const auto normal = find_entry(prop, kSlotNormal);
    if (normal == n.slots.end() || (normal->key >> 56U) == kLayerDefault ||
        normal->value.kind != Decl::Kind::kValue || normal->value.value.type() != PropType::k_color) {
      continue;
    }
    const Color base = normal->value.value.as_color();
    const std::uint64_t base_key = normal->key;
    for (const std::uint8_t slot : {kSlotHover, kSlotActive}) {
      const auto it = find_entry(prop, slot);
      if (it == n.slots.end() || (it->key >> 56U) != kLayerDefault) {
        continue;
      }
      const bool up = slot == kSlotHover;
      const int pct = std::clamp(
          host_->token_int(up ? DG_TOKEN_SIZE_HOVER_LIGHTEN : DG_TOKEN_SIZE_PRESS_DARKEN)
              .value_or(up ? 12 : 20),
          0, 100);
      const std::uint8_t target = up ? 255 : 0;
      it->value.value = PropValue::color(Color::rgba(
          mix8(base.red(), target, pct), mix8(base.green(), target, pct),
          mix8(base.blue(), target, pct), base.alpha()));
      it->key = base_key;
    }
  }
  std::sort(n.slots.begin(), n.slots.end(), [](const NodeInfo::Entry& a, const NodeInfo::Entry& b) {
    return a.prop != b.prop ? a.prop < b.prop : a.slot < b.slot;
  });
  n.slot_mask = 0;
  for (const NodeInfo::Entry& e : n.slots) {
    n.slot_mask = static_cast<std::uint16_t>(n.slot_mask | ((1U << e.slot) & ~1U));
  }
}

// Picks one slot per prop for the node's current state (priority disabled >
// active > hover > focus > focus-visible > selected > checked; unset -> normal), inherits the
// text props nobody set and writes what changed.
void Engine::apply(NodeId id, const Resolved* already) {
  NodeInfo& n = info(id);
  std::uint8_t state = n.state;
  if ((n.slot_mask & (1U << kSlotDisabled)) != 0 && host_->disabled(id)) {
    state = static_cast<std::uint8_t>(state | kDisabled);
  }
  static constexpr std::array<std::pair<std::uint8_t, std::uint8_t>, 8> kPriority{{
      {kDisabled, kSlotDisabled}, {kActive, kSlotActive}, {kHover, kSlotHover},
      {kFocus, kSlotFocus}, {kFocusVisible, kSlotFocusVisible}, {kFocusWithin, kSlotFocusWithin},
      {kSelected, kSlotSelected}, {kChecked, kSlotChecked}}};
  std::vector<Resolved> next;
  const std::vector<NodeInfo::Entry>& src = n.merged ? n.slots : n.sheet;
  next.reserve(src.size() + 2);
  for (std::size_t i = 0; i < src.size();) {
    const std::uint16_t prop = src[i].prop;
    std::size_t end = i;
    while (end < src.size() && src[end].prop == prop) {
      ++end;
    }
    const NodeInfo::Entry* pick = nullptr;
    for (const auto& [bit, slot] : kPriority) {
      if ((state & bit) == 0) {
        continue;
      }
      for (std::size_t k = i; k < end && pick == nullptr; ++k) {
        pick = src[k].slot == slot ? &src[k] : nullptr;
      }
      if (pick != nullptr) {
        break;
      }
    }
    if (pick == nullptr && src[i].slot == kSlotNormal) {
      pick = &src[i];
    }
    if (pick != nullptr) {
      if (pick->decl == nullptr) {
        next.push_back(pick->value);
      } else if (const std::optional<Resolved> r = resolve(*pick->decl)) {
        next.push_back(*r);
      }
    }
    i = end;
  }
  // Inheritance: text props nobody set come from the parent's picked value.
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
  // currentColor: the node's own (possibly inherited) text colour.
  for (Resolved& r : next) {
    if (r.kind != Decl::Kind::kCurrentColor) {
      continue;
    }
    r.kind = Decl::Kind::kValue;
    r.value = PropValue::color(Color{});
    for (const Resolved& t : next) {
      if (t.prop == DG_PROP_TEXT_COLOR) {
        r.value = t.value;
        break;
      }
    }
  }
  std::sort(next.begin(), next.end(),
            [](const Resolved& a, const Resolved& b) { return write_key(a.prop) < write_key(b.prop); });

  // Diff against what this node already has and write only the changes.
  NodeInfo& self = info(id);
  bool inherited_changed = false;
  const auto is_opaque = [&](std::uint16_t prop) {
    return std::find(self.inline_props.begin(), self.inline_props.end(), prop) !=
           self.inline_props.end();
  };
  const auto put = [&](const Resolved& r) {
    if (is_opaque(r.prop) || (already != nullptr && already->prop == r.prop && already->same(r))) {
      return;
    }
    host_->write(id, r);
    ++stats_.writes;
  };
  std::size_t oi = 0;
  for (const Resolved& r : next) {
    while (oi < self.applied.size() && write_key(self.applied[oi].prop) < write_key(r.prop)) {
      put(initial_value(self.applied[oi].prop));
      inherited_changed = inherited_changed || inherited(self.applied[oi].prop);
      ++oi;
    }
    const bool existed = oi < self.applied.size() && self.applied[oi].prop == r.prop;
    if (!existed || !self.applied[oi].same(r)) {
      put(r);
      inherited_changed = inherited_changed || inherited(r.prop);
    }
    if (existed) {
      ++oi;
    }
  }
  for (; oi < self.applied.size(); ++oi) {
    put(initial_value(self.applied[oi].prop));
    inherited_changed = inherited_changed || inherited(self.applied[oi].prop);
  }
  self.applied = std::move(next);
  if (inherited_changed && !bulk_) {
    for (const NodeId child : host_->children(id)) {
      queue(info(child), child, false);
    }
  }
}

void Engine::flush() {
  // Parents before children where the queue allows; a child that was applied
  // before its parent changed an inherited prop is re-queued by the parent.
  std::size_t i = 0;
  while (i < dirty_.size()) {
    const NodeId id = dirty_[i++];
    if (!host_->alive(id)) {
      continue;
    }
    NodeInfo& n = info(id);
    n.queued = false;
    const bool rematch = n.rematch;
    n.rematch = false;
    if (rematch) {
      restyle_node(id);
    } else {
      ++stats_.repicked;
      apply(id);
    }
  }
  dirty_.clear();
}

void Engine::restyle_all(NodeId root, bool rematch) {
  dirty_.clear();
  for (NodeInfo& n : infos_) {
    n.queued = false;
    n.rematch = false;
  }
  bulk_ = true;
  std::vector<NodeId> stack{root};
  while (!stack.empty()) {
    const NodeId id = stack.back();
    stack.pop_back();
    if (rematch || !info(id).matched) {
      restyle_node(id);
    } else {
      // Token / theme refresh: the matched rules did not change, only what
      // their var()s resolve to. Re-merge (derived colours) and re-pick.
      NodeInfo& n = info(id);
      if (n.merged) {
        merge(n);
      }
      apply(id);
    }
    for (const NodeId child : host_->children(id)) {
      stack.push_back(child);
    }
  }
  bulk_ = false;
}

}  // namespace dg::style
