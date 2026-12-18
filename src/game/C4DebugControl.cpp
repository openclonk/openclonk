/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2026, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 */

/* Live IPC control socket for autonomous and collaborative debugging/editing */

#include "C4Include.h"
#include "C4ForbidLibraryCompilation.h"
#include "game/C4DebugControl.h"

#include "config/C4Reloc.h"
#include "editor/C4Console.h"
#include "editor/C4EditorDefinitionTree.h"
#include "game/C4Application.h"
#include "game/C4Game.h"
#include "game/C4ScriptInspection.h"
#include "game/C4GraphicsSystem.h"
#include "game/C4Viewport.h"
#include "graphics/C4Surface.h"
#include "graphics/StdPNG.h"
#include "gui/C4Gui.h"
#include "gui/C4KeyboardInput.h"
#include "gui/C4MessageInput.h"
#include "gui/C4MouseControl.h"
#include "gui/C4ScriptGuiWindow.h"
#include "landscape/C4Landscape.h"
#include "landscape/C4Material.h"
#include "object/C4Def.h"
#include "object/C4DefList.h"
#include "object/C4GameObjects.h"
#include "object/C4Object.h"
#include "player/C4PlayerList.h"
#include "script/C4AulExec.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <vector>

#if !defined(OC_PLATFORM_WEB)
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketFd = SOCKET;
static constexpr SocketFd kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
using SocketFd = int;
static constexpr SocketFd kInvalidSocket = -1;
#endif
#endif

namespace {

// --- Minimal zero-dependency JSON helpers ---

std::string JsonEscape(const std::string &s)
{
	std::string out;
	out.reserve(s.size() + 2);
	out.push_back('"');
	for (unsigned char c : s)
	{
		switch (c)
		{
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20)
			{
				char buf[8];
				snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
				out += buf;
			}
			else
			{
				out.push_back(static_cast<char>(c));
			}
			break;
		}
	}
	out.push_back('"');
	return out;
}

std::string JsonStringArray(const std::vector<std::string> &items)
{
	std::ostringstream os;
	os << "[";
	for (size_t i = 0; i < items.size(); ++i)
	{
		if (i > 0) os << ",";
		os << JsonEscape(items[i]);
	}
	os << "]";
	return os.str();
}

std::string ToLowerAscii(std::string s)
{
	for (char &c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

#ifndef USE_CONSOLE
std::string StripMarkup(const std::string &in)
{
	std::string out;
	out.reserve(in.size());
	bool in_tag = false;
	for (char c : in)
	{
		if (c == '<') { in_tag = true; continue; }
		if (c == '>') { in_tag = false; continue; }
		if (!in_tag) out.push_back(c);
	}
	return out;
}
#endif

struct LogDelta
{
	std::vector<std::string> logs;
	std::vector<std::string> warnings;
	std::vector<std::string> errors;
};

class LogDeltaCapture
{
public:
	LogDeltaCapture()
	{
		log_path = C4Config::Active().AtUserDataPath(C4CFN_Log);
		std::ifstream in(log_path, std::ios::binary | std::ios::ate);
		if (in) start_pos = static_cast<std::streamoff>(in.tellg());
	}

	LogDelta Finish() const
	{
		LogDelta d;
		std::ifstream in(log_path, std::ios::binary);
		if (!in) return d;
		in.seekg(0, std::ios::end);
		std::streamoff end_pos = static_cast<std::streamoff>(in.tellg());
		if (end_pos <= start_pos) return d;
		in.seekg(start_pos);
		std::string chunk(static_cast<size_t>(end_pos - start_pos), '\0');
		in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
		std::istringstream ss(chunk);
		std::string line;
		while (std::getline(ss, line))
		{
			if (!line.empty() && line.back() == '\r') line.pop_back();
			// Strip leading [HH:MM:SS] timestamp if present
			if (line.size() > 11 && line[0] == '[' && line[9] == ']' && line[10] == ' ')
				line = line.substr(11);
			if (line.empty()) continue;
			d.logs.push_back(line);
			if (line.find("ERROR:") != std::string::npos || line.find("FATAL ERROR:") != std::string::npos)
				d.errors.push_back(line);
			else if (line.find("WARNING:") != std::string::npos)
				d.warnings.push_back(line);
		}
		return d;
	}

private:
	std::string log_path;
	std::streamoff start_pos = 0;
};

struct ButtonAccessor : public C4GUI::Button
{
	static std::string Text(const C4GUI::Button *b)
	{
		return b ? static_cast<const ButtonAccessor *>(b)->sText : std::string();
	}
};

struct EditCursorAccessor : public C4EditCursor
{
	static float CursorX(const C4EditCursor &ec) { return static_cast<const EditCursorAccessor &>(ec).X; }
	static float CursorY(const C4EditCursor &ec) { return static_cast<const EditCursorAccessor &>(ec).Y; }
	static float CursorZoom(const C4EditCursor &ec) { return static_cast<const EditCursorAccessor &>(ec).Zoom; }
};

void SerializeObjectJson(std::ostringstream &os, C4Object *obj)
{
	const char *act_name = (obj->GetAction() && obj->GetAction()->GetName()) ? obj->GetAction()->GetName() : "";
	const char *obj_name = obj->GetName() ? obj->GetName() : "";
	os << "{"
	   << "\"num\":" << obj->Number
	   << ",\"id\":" << JsonEscape(obj->id.ToString())
	   << ",\"name\":" << JsonEscape(obj_name)
	   << ",\"x\":" << obj->GetX()
	   << ",\"y\":" << obj->GetY()
	   << ",\"vx\":" << fixtoi(obj->xdir * 10)
	   << ",\"vy\":" << fixtoi(obj->ydir * 10)
	   << ",\"energy\":" << (obj->Energy / 1000)
	   << ",\"owner\":" << obj->Owner
	   << ",\"category\":" << obj->Category
	   << ",\"alive\":" << (obj->GetAlive() ? "true" : "false")
	   << ",\"action\":" << JsonEscape(act_name)
	   << ",\"contained\":" << (obj->Contained ? obj->Contained->Number : 0)
	   << "}";
}

struct GuiWidgetInfo
{
	std::string type;
	std::string label;
	std::string tooltip;
	int32_t x = 0, y = 0, w = 0, h = 0;
	int32_t cx = 0, cy = 0;
	std::optional<bool> checked;
	C4GUI::Tabular *tabular = nullptr;
	struct TabInfo { int32_t index; std::string title; bool active; };
	std::vector<TabInfo> tabs;
};

#ifndef USE_CONSOLE
void CollectGuiElements(C4GUI::Element *el, std::vector<GuiWidgetInfo> &out, int depth = 0)
{
	if (!el || depth > 24 || !el->IsVisible()) return;

	C4Rect rc = el->GetBounds();
	int32_t bx = 0, by = 0;
	el->ClientPos2ScreenPos(bx, by);
	int32_t cx = bx + rc.Wdt / 2;
	int32_t cy = by + rc.Hgt / 2;
	std::string tip = el->GetToolTip() ? StripMarkup(el->GetToolTip()) : std::string();

	if (auto *tab = dynamic_cast<C4GUI::Tabular *>(el))
	{
		GuiWidgetInfo info;
		info.type = "tabular";
		info.tooltip = tip;
		info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
		info.cx = cx; info.cy = cy;
		info.tabular = tab;
		int32_t count = tab->GetSheetCount();
		int32_t active_idx = tab->GetActiveSheetIndex();
		for (int32_t i = 0; i < count; ++i)
		{
			if (auto *sh = tab->GetSheet(i))
				info.tabs.push_back({i, StripMarkup(sh->GetTitle() ? sh->GetTitle() : ""), i == active_idx});
		}
		out.push_back(std::move(info));
		// Only recurse into the active sheet so hidden tabs' widgets aren't reported as clickable
		if (auto *active = tab->GetActiveSheet())
			CollectGuiElements(active, out, depth + 1);
		return;
	}

	if (auto *btn = dynamic_cast<C4GUI::Button *>(el))
	{
		GuiWidgetInfo info;
		info.type = "button";
		info.label = StripMarkup(ButtonAccessor::Text(btn));
		info.tooltip = tip;
		info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
		info.cx = cx; info.cy = cy;
		out.push_back(std::move(info));
	}
	else if (auto *cb = dynamic_cast<C4GUI::CheckBox *>(el))
	{
		GuiWidgetInfo info;
		info.type = "checkbox";
		info.label = StripMarkup(cb->GetText() ? cb->GetText() : "");
		info.tooltip = tip;
		info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
		// CheckBox::MouseInput only accepts clicks inside the left [0..Hgt] square box.
		info.cx = bx + std::min(rc.Wdt, rc.Hgt) / 2;
		info.cy = cy;
		info.checked = cb->GetChecked();
		out.push_back(std::move(info));
	}
	else if (auto *combo = dynamic_cast<C4GUI::ComboBox *>(el))
	{
		GuiWidgetInfo info;
		info.type = "combobox";
		info.label = StripMarkup(combo->GetText() ? combo->GetText() : "");
		info.tooltip = tip;
		info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
		info.cx = cx; info.cy = cy;
		out.push_back(std::move(info));
	}
	else if (auto *edit = dynamic_cast<C4GUI::Edit *>(el))
	{
		GuiWidgetInfo info;
		info.type = "edit";
		info.label = StripMarkup(edit->GetText() ? edit->GetText() : "");
		info.tooltip = tip;
		info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
		info.cx = cx; info.cy = cy;
		out.push_back(std::move(info));
	}
	else if (auto *lbl = dynamic_cast<C4GUI::Label *>(el))
	{
		std::string txt = StripMarkup(lbl->GetText() ? lbl->GetText() : "");
		if (!txt.empty())
		{
			GuiWidgetInfo info;
			info.type = "label";
			info.label = std::move(txt);
			info.tooltip = tip;
			info.x = bx; info.y = by; info.w = rc.Wdt; info.h = rc.Hgt;
			info.cx = cx; info.cy = cy;
			out.push_back(std::move(info));
		}
	}

	if (auto *cont = dynamic_cast<C4GUI::Container *>(el))
	{
		for (C4GUI::Element *child = cont->GetFirst(); child; child = child->GetNext())
			CollectGuiElements(child, out, depth + 1);
	}
}
#endif // !USE_CONSOLE

const char *EditModeName(int mode)
{
	switch (mode)
	{
	case C4CNS_ModePlay: return "play";
	case C4CNS_ModeEdit: return "edit";
	case C4CNS_ModeCreateObject: return "create_object";
	case C4CNS_ModeDraw: return "draw";
	default: return "unknown";
	}
}

void SerializeEditorSelectionFields(std::ostringstream &os)
{
	const int mode = C4Application::Instance().Console.EditCursor.GetMode();
	os << ",\"mode\":" << mode
	   << ",\"mode_name\":" << JsonEscape(EditModeName(mode))
	   << ",\"cursor\":{\"x\":" << EditCursorAccessor::CursorX(C4Application::Instance().Console.EditCursor)
	   << ",\"y\":" << EditCursorAccessor::CursorY(C4Application::Instance().Console.EditCursor)
	   << ",\"zoom\":" << EditCursorAccessor::CursorZoom(C4Application::Instance().Console.EditCursor) << "}"
	   << ",\"selected\":[";
	auto &sel = C4Application::Instance().Console.EditCursor.GetSelection();
	bool first = true;
	for (const C4Value &v : sel)
	{
		C4Object *obj = v.getObj();
		if (!obj || obj->Status != C4OS_NORMAL) continue;
		if (!first) os << ",";
		first = false;
		SerializeObjectJson(os, obj);
	}
	os << "]";
}

void SerializeViewportsField(std::ostringstream &os)
{
	os << ",\"viewports\":[";
	bool first_vp = true;
	for (C4Viewport *vp = C4Application::Instance().Viewports.GetFirstViewport(); vp; vp = vp->GetNext())
	{
		if (!first_vp) os << ",";
		first_vp = false;
		os << "{\"x\":" << vp->GetViewX()
		   << ",\"y\":" << vp->GetViewY()
		   << ",\"w\":" << vp->ViewWdt
		   << ",\"h\":" << vp->ViewHgt
		   << ",\"zoom\":" << vp->GetZoom()
		   << ",\"player\":" << vp->GetPlayer() << "}";
	}
	os << "]";
}

struct JsonVal
{
	enum class Type { Null, Bool, Int, Double, String, Raw };
	Type type = Type::Null;
	bool b = false;
	int64_t i = 0;
	double d = 0.0;
	std::string s;
};

struct JsonObject
{
	std::map<std::string, JsonVal> fields;

	bool Has(const std::string &k) const { return fields.find(k) != fields.end(); }
	std::string GetString(const std::string &k, const std::string &def = {}) const
	{
		auto it = fields.find(k);
		if (it != fields.end() && it->second.type == JsonVal::Type::String) return it->second.s;
		return def;
	}
	std::optional<int64_t> GetInt(const std::string &k) const
	{
		auto it = fields.find(k);
		if (it == fields.end()) return std::nullopt;
		if (it->second.type == JsonVal::Type::Int) return it->second.i;
		if (it->second.type == JsonVal::Type::Double) return static_cast<int64_t>(it->second.d);
		return std::nullopt;
	}
	std::optional<double> GetDouble(const std::string &k) const
	{
		auto it = fields.find(k);
		if (it == fields.end()) return std::nullopt;
		if (it->second.type == JsonVal::Type::Double) return it->second.d;
		if (it->second.type == JsonVal::Type::Int) return static_cast<double>(it->second.i);
		return std::nullopt;
	}
	bool GetBool(const std::string &k, bool def = false) const
	{
		auto it = fields.find(k);
		if (it != fields.end() && it->second.type == JsonVal::Type::Bool) return it->second.b;
		return def;
	}
	std::string FormatIdPrefix() const
	{
		auto it = fields.find("id");
		if (it == fields.end()) return {};
		switch (it->second.type)
		{
		case JsonVal::Type::Int: return "\"id\":" + std::to_string(it->second.i) + ",";
		case JsonVal::Type::String: return "\"id\":" + JsonEscape(it->second.s) + ",";
		default: return {};
		}
	}
};

class MiniJsonParser
{
public:
	explicit MiniJsonParser(const std::string &src) : s(src) {}

	bool ParseObject(JsonObject &out, std::string &err)
	{
		SkipWs();
		if (!Consume('{')) { err = "expected '{'"; return false; }
		SkipWs();
		if (Peek() == '}') { ++pos; return true; }
		while (true)
		{
			SkipWs();
			std::string key;
			if (!ParseString(key, err)) return false;
			SkipWs();
			if (!Consume(':')) { err = "expected ':'"; return false; }
			SkipWs();
			JsonVal val;
			if (!ParseValue(val, err)) return false;
			out.fields[std::move(key)] = std::move(val);
			SkipWs();
			if (Consume('}')) return true;
			if (!Consume(',')) { err = "expected ',' or '}'"; return false; }
		}
	}

private:
	const std::string &s;
	size_t pos = 0;

	char Peek() const { return pos < s.size() ? s[pos] : '\0'; }
	bool Consume(char c) { if (Peek() == c) { ++pos; return true; } return false; }
	void SkipWs() { while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos; }

	bool ParseString(std::string &out, std::string &err)
	{
		if (!Consume('"')) { err = "expected string"; return false; }
		out.clear();
		while (pos < s.size())
		{
			char c = s[pos++];
			if (c == '"') return true;
			if (c == '\\')
			{
				if (pos >= s.size()) { err = "unterminated escape"; return false; }
				char e = s[pos++];
				switch (e)
				{
				case '"': out.push_back('"'); break;
				case '\\': out.push_back('\\'); break;
				case '/': out.push_back('/'); break;
				case 'b': out.push_back('\b'); break;
				case 'f': out.push_back('\f'); break;
				case 'n': out.push_back('\n'); break;
				case 'r': out.push_back('\r'); break;
				case 't': out.push_back('\t'); break;
				case 'u':
				{
					if (pos + 4 > s.size()) { err = "invalid \\u escape"; return false; }
					unsigned code = 0;
					for (int i = 0; i < 4; ++i)
					{
						char h = s[pos++];
						code <<= 4;
						if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
						else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
						else { err = "invalid hex in \\u"; return false; }
					}
					if (code < 0x80)
					{
						out.push_back(static_cast<char>(code));
					}
					else if (code < 0x800)
					{
						out.push_back(static_cast<char>(0xC0 | (code >> 6)));
						out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
					}
					else
					{
						out.push_back(static_cast<char>(0xE0 | (code >> 12)));
						out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
						out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
					}
					break;
				}
				default:
					err = "unknown escape sequence";
					return false;
				}
			}
			else
			{
				out.push_back(c);
			}
		}
		err = "unterminated string";
		return false;
	}

	bool SkipComposite(char open, char close, std::string &err)
	{
		if (!Consume(open)) return false;
		int depth = 1;
		while (pos < s.size() && depth > 0)
		{
			char c = s[pos];
			if (c == '"')
			{
				std::string dummy;
				if (!ParseString(dummy, err)) return false;
				continue;
			}
			++pos;
			if (c == open) ++depth;
			else if (c == close) --depth;
		}
		if (depth != 0) { err = "unterminated nested value"; return false; }
		return true;
	}

	bool ParseValue(JsonVal &out, std::string &err)
	{
		char c = Peek();
		if (c == '"')
		{
			out.type = JsonVal::Type::String;
			return ParseString(out.s, err);
		}
		if (c == '{')
		{
			size_t start = pos;
			if (!SkipComposite('{', '}', err)) return false;
			out.type = JsonVal::Type::Raw;
			out.s = s.substr(start, pos - start);
			return true;
		}
		if (c == '[')
		{
			size_t start = pos;
			if (!SkipComposite('[', ']', err)) return false;
			out.type = JsonVal::Type::Raw;
			out.s = s.substr(start, pos - start);
			return true;
		}
		if (s.compare(pos, 4, "true") == 0) { pos += 4; out.type = JsonVal::Type::Bool; out.b = true; return true; }
		if (s.compare(pos, 5, "false") == 0) { pos += 5; out.type = JsonVal::Type::Bool; out.b = false; return true; }
		if (s.compare(pos, 4, "null") == 0) { pos += 4; out.type = JsonVal::Type::Null; return true; }
		if (c == '-' || (c >= '0' && c <= '9'))
		{
			size_t start = pos;
			if (s[pos] == '-') ++pos;
			bool is_float = false;
			while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
			if (pos < s.size() && s[pos] == '.')
			{
				is_float = true;
				++pos;
				while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
			}
			if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E'))
			{
				is_float = true;
				++pos;
				if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
				while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
			}
			std::string num = s.substr(start, pos - start);
			if (is_float)
			{
				out.type = JsonVal::Type::Double;
				out.d = std::strtod(num.c_str(), nullptr);
			}
			else
			{
				out.type = JsonVal::Type::Int;
				out.i = std::strtoll(num.c_str(), nullptr, 10);
			}
			return true;
		}
		err = "unexpected token";
		return false;
	}
};

#if !defined(OC_PLATFORM_WEB)

void CloseSocketFd(SocketFd fd)
{
	if (fd == kInvalidSocket) return;
#ifdef _WIN32
	closesocket(fd);
#else
	close(fd);
#endif
}

bool SetNonBlocking(SocketFd fd)
{
#ifdef _WIN32
	u_long mode = 1;
	return ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0) return false;
	return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

bool WouldBlock()
{
#ifdef _WIN32
	int err = WSAGetLastError();
	return err == WSAEWOULDBLOCK;
#else
	return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}

struct ClientConn
{
	SocketFd fd = kInvalidSocket;
	std::string read_buf;
	std::string write_buf;
	bool close_after_write = false;
};

struct PendingScreenReq
{
	SocketFd fd = kInvalidSocket;
	std::string id_prefix;
	std::string path;
};

struct PendingWorldReq
{
	SocketFd fd = kInvalidSocket;
	std::string id_prefix;
	std::string path;
	float zoom = 1.0f;
};

struct PendingStepReq
{
	bool active = false;
	SocketFd fd = kInvalidSocket;
	std::string id_prefix;
	int32_t target_frame = 0;
};

struct PendingReloadReq
{
	bool active = false;
	SocketFd fd = kInvalidSocket;
	std::string id_prefix;
	std::string target;
	std::string saved_players;
	std::string saved_defs;
	bool pause_after = false;
	bool saw_transition = false;
	std::unique_ptr<LogDeltaCapture> log_cap;
};

struct ServerState
{
	SocketFd listen_fd = kInvalidSocket;
	std::string unix_path;
	const char *app_state_name = "Unknown";
	int32_t render_frame = 0;
	std::vector<ClientConn> clients;
	std::vector<PendingScreenReq> pending_screens;
	std::vector<PendingWorldReq> pending_worlds;
	PendingStepReq pending_step;
	PendingReloadReq pending_reload;

	ClientConn *FindClient(SocketFd fd)
	{
		for (auto &c : clients)
			if (c.fd == fd) return &c;
		return nullptr;
	}

	void SendLine(SocketFd fd, const std::string &json_line)
	{
		ClientConn *c = FindClient(fd);
		if (!c) return;
		c->write_buf += json_line;
		c->write_buf.push_back('\n');
		FlushClient(*c);
	}

	void SendError(SocketFd fd, const std::string &id_prefix, const std::string &msg)
	{
		SendLine(fd, "{" + id_prefix + "\"ok\":false,\"error\":" + JsonEscape(msg) + "}");
	}

	bool FlushClient(ClientConn &c)
	{
		while (!c.write_buf.empty())
		{
#ifdef _WIN32
			int n = send(c.fd, c.write_buf.data(), static_cast<int>(c.write_buf.size()), 0);
#elif defined(__APPLE__)
			ssize_t n = send(c.fd, c.write_buf.data(), c.write_buf.size(), 0);
#else
			ssize_t n = send(c.fd, c.write_buf.data(), c.write_buf.size(), MSG_NOSIGNAL);
#endif
			if (n > 0)
			{
				c.write_buf.erase(0, static_cast<size_t>(n));
			}
			else if (n < 0 && WouldBlock())
			{
				return true;
			}
			else
			{
				return false;
			}
		}
		return true;
	}

	void RemoveClientPending(SocketFd fd)
	{
		pending_screens.erase(
			std::remove_if(pending_screens.begin(), pending_screens.end(),
				[fd](const PendingScreenReq &r) { return r.fd == fd; }),
			pending_screens.end());
		pending_worlds.erase(
			std::remove_if(pending_worlds.begin(), pending_worlds.end(),
				[fd](const PendingWorldReq &r) { return r.fd == fd; }),
			pending_worlds.end());
		if (pending_step.active && pending_step.fd == fd)
		{
			pending_step.active = false;
			pending_step.fd = kInvalidSocket;
		}
		if (pending_reload.active && pending_reload.fd == fd)
		{
			// Keep pending_reload active so saved_players/saved_defs still restore cleanly; just drop reply fd.
			pending_reload.fd = kInvalidSocket;
		}
	}

	void CloseClient(size_t idx)
	{
		SocketFd fd = clients[idx].fd;
		RemoveClientPending(fd);
		CloseSocketFd(fd);
		clients.erase(clients.begin() + static_cast<ptrdiff_t>(idx));
	}

	void HandleCommand(SocketFd fd, const std::string &line)
	{
		JsonObject req;
		std::string err;
		MiniJsonParser parser(line);
		if (!parser.ParseObject(req, err))
		{
			SendError(fd, {}, "invalid JSON: " + err);
			return;
		}
		const std::string id_prefix = req.FormatIdPrefix();
		const std::string cmd = req.GetString("cmd");
		if (cmd.empty())
		{
			SendError(fd, id_prefix, "missing 'cmd' field");
			return;
		}

		if (cmd == "ping")
		{
			SendLine(fd, "{" + id_prefix + "\"ok\":true,\"pong\":true}");
		}
		else if (cmd == "status")
		{
			std::ostringstream os;
			os << "{" << id_prefix
			   << "\"ok\":true"
			   << ",\"state\":" << JsonEscape(app_state_name ? app_state_name : "Unknown")
			   << ",\"is_editor\":" << (C4Application::Instance().isEditor ? "true" : "false")
			   << ",\"is_running\":" << (C4Game::Active().IsRunning ? "true" : "false")
			   << ",\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
			   << ",\"game_over\":" << (C4Game::Active().GameOver ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << ",\"render_frame\":" << render_frame
			   << ",\"scenario\":" << JsonEscape(C4Game::Active().ScenarioFilename)
			   << ",\"players\":" << C4Game::Active().Players.GetCount()
			   << ",\"objects\":" << C4Game::Active().Objects.ObjectCount()
			   << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "pause")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			C4Game::Active().Pause();
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "resume")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			if (pending_step.active)
			{
				SendError(pending_step.fd, pending_step.id_prefix, "cancelled by resume");
				pending_step.active = false;
				pending_step.fd = kInvalidSocket;
			}
			C4Game::Active().Unpause();
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "step")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			if (pending_step.active)
			{
				SendError(fd, id_prefix, "step already in progress");
				return;
			}
			int64_t frames = req.GetInt("frames").value_or(1);
			if (frames < 1 || frames > 100000)
			{
				SendError(fd, id_prefix, "frames must be between 1 and 100000");
				return;
			}
			pending_step.active = true;
			pending_step.fd = fd;
			pending_step.id_prefix = id_prefix;
			pending_step.target_frame = C4Game::Active().Clock.FrameCounter + static_cast<int32_t>(frames);
			if (C4Game::Active().IsPaused())
				C4Game::Active().Unpause();
			C4Application::Instance().NextTick();
		}
		else if (cmd == "eval")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			const std::string code = req.GetString("code");
			if (code.empty())
			{
				SendError(fd, id_prefix, "missing 'code' field");
				return;
			}
			C4PropList *target = C4AulScriptEngine::Active().GetPropList();
			if (auto obj_num = req.GetInt("obj"))
			{
				C4Object *obj = C4Game::Active().Objects.SafeObjectPointer(static_cast<int32_t>(*obj_num));
				if (!obj)
				{
					SendError(fd, id_prefix, "object not found: " + std::to_string(*obj_num));
					return;
				}
				target = obj;
			}
			const bool parse_fn = (code.find(';') != std::string::npos);
			std::string script = parse_fn ? ("func _() { " + code + "; }") : code;
			LogDeltaCapture log_cap;
			C4Value result = C4AulScriptEngine::Active().AulExec.DirectExec(target, script.c_str(), "control-socket", false, nullptr, parse_fn);
			LogDelta delta = log_cap.Finish();
			const bool ok = delta.errors.empty();
			std::ostringstream os;
			os << "{" << id_prefix
			   << "\"ok\":" << (ok ? "true" : "false");
			if (!ok)
				os << ",\"error\":" << JsonEscape(delta.errors.front());
			os << ",\"type\":" << JsonEscape(GetC4VName(result.GetType()))
			   << ",\"repr\":" << JsonEscape(result.GetDataString())
			   << ",\"value\":";
			switch (result.GetType())
			{
			case C4V_Nil: os << "null"; break;
			case C4V_Bool: os << (result._getBool() ? "true" : "false"); break;
			case C4V_Int: os << result._getInt(); break;
			case C4V_String:
				os << JsonEscape(result._getStr() ? result._getStr()->GetCStr() : "");
				break;
			default:
				os << JsonEscape(result.GetDataString());
				break;
			}
			if (!delta.errors.empty()) os << ",\"errors\":" << JsonStringArray(delta.errors);
			if (!delta.warnings.empty()) os << ",\"warnings\":" << JsonStringArray(delta.warnings);
			if (!delta.logs.empty()) os << ",\"logs\":" << JsonStringArray(delta.logs);
			os << ",\"frame\":" << C4Game::Active().Clock.FrameCounter << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "console")
		{
			const std::string text = req.GetString("text");
			if (text.empty())
			{
				SendError(fd, id_prefix, "missing 'text' field");
				return;
			}
			bool ok = false;
			if (C4Application::Instance().Console.Active)
			{
				ok = C4Application::Instance().Console.In(text.c_str());
			}
			else if (text[0] == '/')
			{
				ok = C4Game::Active().MessageInput.ProcessCommand(text.c_str());
			}
			else
			{
				ok = C4Game::Active().MessageInput.ProcessInput(text.c_str());
			}
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":" << (ok ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "reload")
		{
			const std::string kind = req.GetString("kind", "def");
			const std::string target = req.GetString("target");
			if (kind == "scenario")
			{
				if (pending_reload.active)
				{
					SendError(fd, id_prefix, "scenario reload already in progress");
					return;
				}
				std::string scenario_path = target.empty() ? C4Game::Active().ScenarioFilename : target;
				if (scenario_path.empty())
				{
					SendError(fd, id_prefix, "no active scenario to reload; specify 'target' scenario path");
					return;
				}
				{
					C4Group test_grp;
					if (!ItemExists(scenario_path.c_str()) && !C4Application::Instance().Reloc.Open(test_grp, scenario_path.c_str()))
					{
						SendError(fd, id_prefix, "scenario not found: " + scenario_path);
						return;
					}
				}
				const bool cancelled_step = pending_step.active;
				if (pending_step.active)
				{
					SendError(pending_step.fd, pending_step.id_prefix, "cancelled by scenario reload");
					pending_step.active = false;
					pending_step.fd = kInvalidSocket;
				}
				const bool same_scenario = (scenario_path == C4Game::Active().ScenarioFilename);
				pending_reload.active = true;
				pending_reload.fd = fd;
				pending_reload.id_prefix = id_prefix;
				pending_reload.target = scenario_path;
				pending_reload.saved_players = C4Game::Active().PlayerFilenames;
				pending_reload.saved_defs = same_scenario ? C4Game::Active().DefinitionFilenames : std::string{};
				pending_reload.pause_after = req.Has("paused") ? req.GetBool("paused", false) : (C4Game::Active().IsPaused() || cancelled_step);
				pending_reload.saw_transition = (std::strcmp(app_state_name ? app_state_name : "", "Game") != 0);
				pending_reload.log_cap = std::make_unique<LogDeltaCapture>();
				C4Application::Instance().OpenGame(scenario_path.c_str());
				C4Application::Instance().NextTick();
				return;
			}
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			if (target.empty())
			{
				SendError(fd, id_prefix, "missing 'target' field");
				return;
			}
			bool ok = false;
			LogDeltaCapture log_cap;
			if (kind == "def")
			{
				C4ID id(target);
				if (id == C4ID::None)
				{
					SendError(fd, id_prefix, "invalid def id: " + target);
					return;
				}
				ok = C4Game::Active().ReloadDef(id);
			}
			else if (kind == "file")
			{
				ok = C4Game::Active().ReloadFile(target.c_str());
			}
			else if (kind == "particle")
			{
				ok = C4Game::Active().ReloadParticle(target.c_str());
			}
			else
			{
				SendError(fd, id_prefix, "unknown reload kind (expected def, file, particle, or scenario): " + kind);
				return;
			}
			LogDelta delta = log_cap.Finish();
			if (!delta.errors.empty()) ok = false;
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":" << (ok ? "true" : "false")
			   << ",\"kind\":" << JsonEscape(kind)
			   << ",\"target\":" << JsonEscape(target)
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter;
			if (!delta.errors.empty())
				os << ",\"error\":" << JsonEscape(delta.errors.front()) << ",\"errors\":" << JsonStringArray(delta.errors);
			if (!delta.warnings.empty())
				os << ",\"warnings\":" << JsonStringArray(delta.warnings);
			if (!delta.logs.empty())
				os << ",\"logs\":" << JsonStringArray(delta.logs);
			os << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "screen")
		{
#ifdef USE_CONSOLE
			SendError(fd, id_prefix, "screen capture is not supported in headless builds");
#else
			const std::string path = req.GetString("path");
			if (path.empty())
			{
				SendError(fd, id_prefix, "missing 'path' field");
				return;
			}
			pending_screens.push_back({fd, id_prefix, path});
#endif
		}
		else if (cmd == "world")
		{
#ifdef USE_CONSOLE
			SendError(fd, id_prefix, "world capture is not supported in headless builds");
#else
			if (C4Application::Instance().isEditor)
			{
				SendError(fd, id_prefix, "world capture is not supported in editor mode; use 'screen'");
				return;
			}
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			const std::string path = req.GetString("path");
			if (path.empty())
			{
				SendError(fd, id_prefix, "missing 'path' field");
				return;
			}
			float zoom = static_cast<float>(req.GetDouble("zoom").value_or(1.0));
			if (zoom <= 0.0f || zoom > 8.0f)
			{
				SendError(fd, id_prefix, "zoom must be in (0, 8]");
				return;
			}
			pending_worlds.push_back({fd, id_prefix, path, zoom});
#endif
		}
		else if (cmd == "click")
		{
			const std::string label = req.GetString("label");
			if (!label.empty())
			{
#ifdef USE_CONSOLE
				SendError(fd, id_prefix, "click by label is not supported in headless builds");
#else
				C4GUI::Screen *scr = C4GUI::Screen::GetScreenS();
				C4GUI::Dialog *dlg = scr ? scr->GetTopDialog() : nullptr;
				const std::string needle = ToLowerAscii(label);
				if (dlg)
				{
					std::vector<GuiWidgetInfo> widgets;
					CollectGuiElements(dlg, widgets);
					// Pass 1: exact match on tab title or interactive widget label; Pass 2: substring match
					for (int pass = 0; pass < 2; ++pass)
					{
						for (const auto &w : widgets)
						{
							if (w.type == "tabular" && w.tabular)
							{
								for (const auto &t : w.tabs)
								{
									std::string hay = ToLowerAscii(t.title);
									bool match = (pass == 0) ? (hay == needle) : (hay.find(needle) != std::string::npos);
									if (match)
									{
										w.tabular->SelectSheet(t.index, true);
										std::ostringstream os;
										os << "{" << id_prefix << "\"ok\":true,\"type\":\"tab\",\"matched\":"
										   << JsonEscape(t.title) << ",\"tab_index\":" << t.index << "}";
										SendLine(fd, os.str());
										return;
									}
								}
							}
							else if (w.type == "button" || w.type == "checkbox" || w.type == "combobox" || w.type == "edit")
							{
								std::string hay = ToLowerAscii(w.label);
								std::string hay_tip = ToLowerAscii(w.tooltip);
								bool match = (pass == 0)
									? (hay == needle || (!hay_tip.empty() && hay_tip == needle))
									: ((!hay.empty() && hay.find(needle) != std::string::npos) ||
									   (!hay_tip.empty() && hay_tip.find(needle) != std::string::npos));
								if (match)
								{
									C4GUI::MouseMove(C4MC_Button_None, w.cx, w.cy, 0, nullptr);
									C4GUI::MouseMove(C4MC_Button_LeftDown, w.cx, w.cy, 0, nullptr);
									C4GUI::MouseMove(C4MC_Button_LeftUp, w.cx, w.cy, 0, nullptr);
									std::ostringstream os;
									os << "{" << id_prefix << "\"ok\":true,\"type\":" << JsonEscape(w.type)
									   << ",\"matched\":" << JsonEscape(w.label.empty() ? w.tooltip : w.label)
									   << ",\"x\":" << w.cx << ",\"y\":" << w.cy << "}";
									SendLine(fd, os.str());
									return;
								}
							}
						}
					}
				}
				// Fall back to in-game C4ScriptGuiWindow elements (crafting, interaction, inventory, dialogue menus)
				if (C4Game::Active().IsRunning && C4Game::Active().ScriptGuiRoot)
				{
					int32_t gui_plr = static_cast<int32_t>(req.GetInt("player").value_or(-1));
					int32_t vp_off_x = 0, vp_off_y = 0;
					C4Viewport *vp = (gui_plr >= 0) ? C4Application::Instance().Viewports.GetViewport(gui_plr) : C4Application::Instance().Viewports.GetFirstViewport();
					if (!vp) vp = C4Application::Instance().Viewports.GetFirstViewport();
					if (vp)
					{
						if (gui_plr < 0 && vp->GetPlayer() != NO_OWNER) gui_plr = vp->GetPlayer();
						vp_off_x = vp->last_gui_draw_cgo.X;
						vp_off_y = vp->last_gui_draw_cgo.Y;
					}
					if (gui_plr < 0) gui_plr = 0;
					std::vector<C4ScriptGuiWindow::DebugElementInfo> script_elems;
					C4Game::Active().ScriptGuiRoot->CollectDebugElements(gui_plr, script_elems);
					const int64_t want_idx = std::max<int64_t>(0, req.GetInt("index").value_or(0));
					// Pass 0: clickable exact; Pass 1: clickable substring; Pass 2: any exact; Pass 3: any substring
					for (int pass = 0; pass < 4; ++pass)
					{
						const bool require_clickable = (pass < 2);
						const bool exact = (pass % 2 == 0);
						std::vector<const C4ScriptGuiWindow::DebugElementInfo *> hits;
						for (const auto &e : script_elems)
						{
							if (require_clickable && !e.clickable) continue;
							const std::string hay_sym = ToLowerAscii(e.symbol);
							const std::string hay_lbl = ToLowerAscii(StripMarkup(e.text));
							const std::string hay_tip = ToLowerAscii(StripMarkup(e.tooltip));
							auto matches = [&](const std::string &h) {
								if (h.empty()) return false;
								return exact ? (h == needle) : (h.find(needle) != std::string::npos);
							};
							if (matches(hay_sym) || matches(hay_lbl) || matches(hay_tip))
								hits.push_back(&e);
						}
						if (!hits.empty())
						{
							if (want_idx >= static_cast<int64_t>(hits.size()))
							{
								SendError(fd, id_prefix, "match index " + std::to_string(want_idx) + " out of range (found " + std::to_string(hits.size()) + " matches)");
								return;
							}
							const auto &e = *hits[static_cast<size_t>(want_idx)];
							const int32_t cx = vp_off_x + e.x + e.w / 2;
							const int32_t cy = vp_off_y + e.y + e.h / 2;
							C4GUI::MouseMove(C4MC_Button_None, cx, cy, 0, nullptr);
							C4GUI::MouseMove(C4MC_Button_LeftDown, cx, cy, 0, nullptr);
							C4GUI::MouseMove(C4MC_Button_LeftUp, cx, cy, 0, nullptr);
							const std::string matched_str = !e.symbol.empty() ? e.symbol
								: (!e.text.empty() ? StripMarkup(e.text) : StripMarkup(e.tooltip));
							std::ostringstream os;
							os << "{" << id_prefix << "\"ok\":true,\"type\":\"script_gui\""
							   << ",\"win_id\":" << e.win_id << ",\"sub_id\":" << e.sub_id
							   << ",\"matched\":" << JsonEscape(matched_str)
							   << ",\"x\":" << cx << ",\"y\":" << cy;
							if (hits.size() > 1)
								os << ",\"match_index\":" << want_idx << ",\"matches\":" << hits.size();
							os << "}";
							SendLine(fd, os.str());
							return;
						}
					}
					if (!dlg && script_elems.empty())
					{
						SendError(fd, id_prefix, "no active GUI dialog or script GUI menu");
						return;
					}
				}
				else if (!dlg)
				{
					SendError(fd, id_prefix, "no active GUI dialog");
					return;
				}
				SendError(fd, id_prefix, "no visible GUI widget, tab, or script GUI element matching label: " + label);
#endif
				return;
			}
			auto x = req.GetInt("x");
			auto y = req.GetInt("y");
			if (!x || !y)
			{
				SendError(fd, id_prefix, "click requires integer 'x' and 'y', or 'label'");
				return;
			}
			const std::string btn = req.GetString("button", "left");
			int down_btn = C4MC_Button_LeftDown;
			int up_btn = C4MC_Button_LeftUp;
			if (btn == "right")
			{
				down_btn = C4MC_Button_RightDown;
				up_btn = C4MC_Button_RightUp;
			}
			else if (btn != "left")
			{
				SendError(fd, id_prefix, "unknown button (expected 'left' or 'right'): " + btn);
				return;
			}
			const int32_t ix = static_cast<int32_t>(*x);
			const int32_t iy = static_cast<int32_t>(*y);
			C4GUI::MouseMove(C4MC_Button_None, ix, iy, 0, nullptr);
			C4GUI::MouseMove(down_btn, ix, iy, 0, nullptr);
			C4GUI::MouseMove(up_btn, ix, iy, 0, nullptr);
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"x\":" << ix << ",\"y\":" << iy
			   << ",\"button\":" << JsonEscape(btn) << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "gui")
		{
#ifdef USE_CONSOLE
			SendError(fd, id_prefix, "gui inspection is not supported in headless builds");
#else
			C4GUI::Screen *scr = C4GUI::Screen::GetScreenS();
			C4GUI::Dialog *dlg = scr ? scr->GetTopDialog() : nullptr;
			std::vector<GuiWidgetInfo> widgets;
			if (dlg) CollectGuiElements(dlg, widgets);
			std::vector<C4ScriptGuiWindow::DebugElementInfo> script_elems;
			int32_t vp_off_x = 0, vp_off_y = 0;
			if (C4Game::Active().IsRunning && C4Game::Active().ScriptGuiRoot)
			{
				int32_t gui_plr = static_cast<int32_t>(req.GetInt("player").value_or(-1));
				C4Viewport *vp = (gui_plr >= 0) ? C4Application::Instance().Viewports.GetViewport(gui_plr) : C4Application::Instance().Viewports.GetFirstViewport();
				if (!vp) vp = C4Application::Instance().Viewports.GetFirstViewport();
				if (vp)
				{
					if (gui_plr < 0 && vp->GetPlayer() != NO_OWNER) gui_plr = vp->GetPlayer();
					vp_off_x = vp->last_gui_draw_cgo.X;
					vp_off_y = vp->last_gui_draw_cgo.Y;
				}
				if (gui_plr < 0) gui_plr = 0;
				C4Game::Active().ScriptGuiRoot->CollectDebugElements(gui_plr, script_elems);
			}
			const bool has_any = (dlg != nullptr) || !script_elems.empty();
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true"
			   << ",\"active\":" << (has_any ? "true" : "false")
			   << ",\"screen\":{\"width\":" << (scr ? scr->GetBounds().Wdt : 0)
			   << ",\"height\":" << (scr ? scr->GetBounds().Hgt : 0) << "}"
			   << ",\"elements\":[";
			size_t emitted = 0;
			for (const auto &w : widgets)
			{
				if (emitted++ > 0) os << ",";
				os << "{\"type\":" << JsonEscape(w.type)
				   << ",\"label\":" << JsonEscape(w.label);
				if (!w.tooltip.empty()) os << ",\"tooltip\":" << JsonEscape(w.tooltip);
				os << ",\"x\":" << w.x << ",\"y\":" << w.y
				   << ",\"w\":" << w.w << ",\"h\":" << w.h
				   << ",\"cx\":" << w.cx << ",\"cy\":" << w.cy;
				if (w.checked.has_value())
					os << ",\"checked\":" << (*w.checked ? "true" : "false");
				if (!w.tabs.empty())
				{
					os << ",\"tabs\":[";
					for (size_t j = 0; j < w.tabs.size(); ++j)
					{
						if (j > 0) os << ",";
						os << "{\"index\":" << w.tabs[j].index
						   << ",\"title\":" << JsonEscape(w.tabs[j].title)
						   << ",\"active\":" << (w.tabs[j].active ? "true" : "false") << "}";
					}
					os << "]";
				}
				os << "}";
			}
			for (const auto &e : script_elems)
			{
				if (emitted++ > 0) os << ",";
				const int32_t ex = vp_off_x + e.x;
				const int32_t ey = vp_off_y + e.y;
				os << "{\"type\":\"script_gui\""
				   << ",\"win_id\":" << e.win_id
				   << ",\"sub_id\":" << e.sub_id
				   << ",\"label\":" << JsonEscape(StripMarkup(e.text));
				if (!e.symbol.empty()) os << ",\"symbol\":" << JsonEscape(e.symbol);
				if (!e.tooltip.empty()) os << ",\"tooltip\":" << JsonEscape(StripMarkup(e.tooltip));
				os << ",\"clickable\":" << (e.clickable ? "true" : "false");
				if (e.focused) os << ",\"focused\":true";
				os << ",\"x\":" << ex << ",\"y\":" << ey
				   << ",\"w\":" << e.w << ",\"h\":" << e.h
				   << ",\"cx\":" << (ex + e.w / 2) << ",\"cy\":" << (ey + e.h / 2) << "}";
			}
			os << "]}";
			SendLine(fd, os.str());
#endif
		}
		else if (cmd == "objects")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			const auto filter_num = req.GetInt("num");
			const std::string filter_id = ToLowerAscii(req.GetString("id"));
			const auto filter_owner = req.GetInt("owner");
			const auto filter_cat = req.GetInt("category");
			const bool alive_only = req.GetBool("alive_only", false);
			const int64_t limit = std::clamp<int64_t>(req.GetInt("limit").value_or(50), 1, 500);

			std::vector<C4Object *> matched;
			int64_t total = 0;
			if (filter_num)
			{
				if (C4Object *obj = C4Game::Active().Objects.SafeObjectPointer(static_cast<int32_t>(*filter_num)))
				{
					if (obj->Status == C4OS_NORMAL)
					{
						matched.push_back(obj);
						total = 1;
					}
				}
			}
			else
			for (C4Object *obj : C4Game::Active().Objects)
			{
				if (!obj || obj->Status != C4OS_NORMAL) continue;
				if (!filter_id.empty())
				{
					std::string oid = ToLowerAscii(obj->id.ToString());
					if (oid != filter_id) continue;
				}
				if (filter_owner && obj->Owner != static_cast<int32_t>(*filter_owner)) continue;
				if (filter_cat && !(obj->Category & static_cast<int32_t>(*filter_cat))) continue;
				if (alive_only && !obj->GetAlive()) continue;
				++total;
				if (static_cast<int64_t>(matched.size()) < limit)
					matched.push_back(obj);
			}

			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << ",\"total\":" << total << ",\"objects\":[";
			for (size_t i = 0; i < matched.size(); ++i)
			{
				if (i > 0) os << ",";
				SerializeObjectJson(os, matched[i]);
			}
			os << "]}";
			SendLine(fd, os.str());
		}
		else if (cmd == "selection")
		{
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true"
			   << ",\"is_editor\":" << (C4Application::Instance().isEditor ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter;
			SerializeEditorSelectionFields(os);
			SerializeViewportsField(os);
			os << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "context")
		{
			const int64_t limit = std::clamp<int64_t>(req.GetInt("limit").value_or(20), 1, 100);
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true"
			   << ",\"state\":" << JsonEscape(app_state_name ? app_state_name : "Unknown")
			   << ",\"is_editor\":" << (C4Application::Instance().isEditor ? "true" : "false")
			   << ",\"is_running\":" << (C4Game::Active().IsRunning ? "true" : "false")
			   << ",\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
			   << ",\"game_over\":" << (C4Game::Active().GameOver ? "true" : "false")
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << ",\"render_frame\":" << render_frame
			   << ",\"scenario\":" << JsonEscape(C4Game::Active().ScenarioFilename)
			   << ",\"players\":" << C4Game::Active().Players.GetCount()
			   << ",\"objects\":" << C4Game::Active().Objects.ObjectCount();
			if (C4Game::Active().IsRunning)
			{
				os << ",\"landscape\":{\"w\":" << C4Game::Active().Landscape.GetWidth()
				   << ",\"h\":" << C4Game::Active().Landscape.GetHeight() << "}";
#ifndef USE_CONSOLE
				if (C4Application::Instance().isEditor)
					SerializeEditorSelectionFields(os);
				if (C4Application::Instance().Viewports.GetFirstViewport())
					SerializeViewportsField(os);
#endif
				// Prioritize player-owned living objects (Clonks/crew) ahead of unowned fauna
				std::vector<C4Object *> owned_living;
				std::vector<C4Object *> wild_living;
				for (C4Object *obj : C4Game::Active().Objects)
				{
					if (!obj || obj->Status != C4OS_NORMAL) continue;
					if (!obj->GetAlive() || !(obj->Category & C4D_Living)) continue;
					if (obj->Owner != NO_OWNER)
						owned_living.push_back(obj);
					else
						wild_living.push_back(obj);
				}
				const int64_t living_total = static_cast<int64_t>(owned_living.size() + wild_living.size());
				os << ",\"living_total\":" << living_total << ",\"living\":[";
				int64_t emitted = 0;
				for (C4Object *obj : owned_living)
				{
					if (emitted >= limit) break;
					if (emitted > 0) os << ",";
					SerializeObjectJson(os, obj);
					++emitted;
				}
				for (C4Object *obj : wild_living)
				{
					if (emitted >= limit) break;
					if (emitted > 0) os << ",";
					SerializeObjectJson(os, obj);
					++emitted;
				}
				os << "]";
			}
			os << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "script_info" || cmd == "check_actions")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			const auto &definitions = C4Game::Active().Definitions;
			const auto name = req.GetString("definition");
			const auto *def = name.empty() ? nullptr : C4ScriptInspection::Find(definitions, name);
			if (!def && (cmd == "script_info" || !name.empty()))
			{
				SendError(fd, id_prefix, "unknown definition");
				return;
			}
			std::ostringstream os;
			os << "{" << id_prefix;
			if (cmd == "script_info")
			{
				const auto callback = req.GetString("callback");
				const auto info = C4ScriptInspection::Inspect(definitions, *def, callback);
				os << "\"ok\":true,\"definition\":" << JsonEscape(name) << ",\"sources\":[";
				for (const auto &source : info.sources)
				{
					if (&source != &info.sources.front()) os << ",";
					os << "{\"path\":" << JsonEscape(source.path) << ",\"role\":" << JsonEscape(source.role) << "}";
				}
				os << "],\"dependents\":" << JsonStringArray(info.dependents);
				if (!callback.empty())
				{
					os << ",\"callback\":" << JsonEscape(callback) << ",\"implementations\":[";
					for (const auto &fn : info.implementations)
					{
						if (&fn != &info.implementations.front()) os << ",";
						os << "{\"path\":" << JsonEscape(fn.path) << ",\"line\":" << fn.line
						   << ",\"native\":" << (fn.native ? "true" : "false") << "}";
					}
					os << "]";
				}
			}
			else
			{
				const auto report = C4ScriptInspection::CheckActions(definitions, def);
				os << "\"ok\":" << (report.missing.empty() ? "true" : "false")
				   << ",\"checked\":" << report.checked << ",\"missing\":[";
				for (const auto &issue : report.missing)
				{
					if (&issue != &report.missing.front()) os << ",";
					os << "{\"definition\":" << JsonEscape(issue.definition) << ",\"action\":" << JsonEscape(issue.action)
					   << ",\"property\":" << JsonEscape(issue.property) << ",\"callback\":" << JsonEscape(issue.callback) << "}";
				}
				os << "]";
			}
			os << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "defs")
		{
			const std::string filter = ToLowerAscii(req.GetString("filter"));
			const auto filter_cat = req.GetInt("category");
			const bool include_all = req.GetBool("all", false);
			const int64_t limit = std::clamp<int64_t>(req.GetInt("limit").value_or(50), 1, 500);
			const bool creator = req.GetBool("creator", false);
			const auto &definitions = C4Game::Active().Definitions;
			struct Match { C4Def *def; std::string name, group; };
			std::vector<Match> matched;
			int64_t total = 0;
			auto consider = [&](C4Def *def, const char *name, const char *group)
			{
				if (!creator && !include_all && !filter_cat && (def->Shape.Wdt <= 0 || def->Shape.Hgt <= 0)) return;
				if (filter_cat && !(def->Category & static_cast<int32_t>(*filter_cat))) return;
				if (!filter.empty() && ToLowerAscii(def->id.ToString()).find(filter) == std::string::npos
				    && ToLowerAscii(name).find(filter) == std::string::npos) return;
				++total;
				if (static_cast<int64_t>(matched.size()) < limit)
					matched.push_back({def, name, group});
			};
			if (creator)
			{
				auto tree = C4EditorDefinitionNode::Build(definitions);
				tree->ForEachDefinition([&](const C4EditorDefinitionNode &node)
				{
					consider(node.def, node.name.c_str(), node.group_path.c_str());
				});
			}
			else
			{
				for (const auto &entry : definitions.table)
					if (auto *def = entry.second)
						consider(def, def->GetName() ? def->GetName() : "", "");
			}
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"total\":" << total << ",\"defs\":[";
			for (size_t i = 0; i < matched.size(); ++i)
			{
				C4Def *def = matched[i].def;
				if (i > 0) os << ",";
				os << "{\"id\":" << JsonEscape(def->id.ToString())
				   << ",\"name\":" << JsonEscape(matched[i].name);
				if (creator) os << ",\"group\":" << JsonEscape(matched[i].group);
				os << ",\"category\":" << def->Category
				   << ",\"w\":" << def->Shape.Wdt
				   << ",\"h\":" << def->Shape.Hgt << "}";
			}
			os << "]}";
			SendLine(fd, os.str());
		}
		else if (cmd == "materials")
		{
			const std::string filter = ToLowerAscii(req.GetString("filter"));
			const bool solid_only = req.GetBool("solid_only", false);
			std::vector<int32_t> matched;
			for (int32_t i = 0; i < C4Game::Active().MaterialMap.Num; ++i)
			{
				const C4Material &mat = C4Game::Active().MaterialMap.Map[i];
				if (solid_only && mat.Density < C4M_Solid) continue;
				if (!filter.empty() && ToLowerAscii(mat.Name).find(filter) == std::string::npos) continue;
				matched.push_back(i);
			}
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"total\":" << matched.size() << ",\"materials\":[";
			for (size_t idx = 0; idx < matched.size(); ++idx)
			{
				const int32_t i = matched[idx];
				const C4Material &mat = C4Game::Active().MaterialMap.Map[i];
				if (idx > 0) os << ",";
				os << "{\"index\":" << i
				   << ",\"name\":" << JsonEscape(mat.Name)
				   << ",\"texture\":" << JsonEscape(mat.sTextureOverlay)
				   << ",\"density\":" << mat.Density
				   << ",\"solid\":" << (mat.Density >= C4M_Solid ? "true" : "false")
				   << ",\"liquid\":" << ((mat.Density >= C4M_Liquid && mat.Density < C4M_Solid) ? "true" : "false")
				   << ",\"dig_free\":" << (mat.DigFree ? "true" : "false")
				   << ",\"blast_free\":" << (mat.BlastFree ? "true" : "false")
				   << ",\"instable\":" << (mat.Instable ? "true" : "false")
				   << ",\"incendiary\":" << (mat.Incendiary ? "true" : "false") << "}";
			}
			os << "]}";
			SendLine(fd, os.str());
		}
		else if (cmd == "save")
		{
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			const std::string path = req.GetString("path");
			const bool export_packed = req.GetBool("export_packed", false);
			LogDeltaCapture log_cap;
			bool ok = C4Application::Instance().Console.SaveScenario(path.empty() ? nullptr : path.c_str(), export_packed);
			LogDelta delta = log_cap.Finish();
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":" << (ok ? "true" : "false")
			   << ",\"path\":" << JsonEscape(path.empty() ? C4Game::Active().ScenarioFilename : path)
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter;
			if (!delta.errors.empty()) os << ",\"errors\":" << JsonStringArray(delta.errors);
			if (!delta.warnings.empty()) os << ",\"warnings\":" << JsonStringArray(delta.warnings);
			os << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "key")
		{
			const std::string name = req.GetString("name");
			if (name.empty())
			{
				SendError(fd, id_prefix, "missing 'name' field");
				return;
			}
			const std::string state = req.GetString("state", "tap");
			if (state != "tap" && state != "down" && state != "up")
			{
				SendError(fd, id_prefix, "unknown key state (expected tap, down, or up): " + state);
				return;
			}
			C4KeyCode code = C4KeyCodeEx::String2KeyCode(name);
			if (code == KEY_Default || code == KEY_Undefined)
			{
				SendError(fd, id_prefix, "unknown key name: " + name);
				return;
			}
			if (state == "tap" || state == "down")
				C4Game::Active().DoKeyboardInput(code, KEYEV_Down, false, false, false, false, nullptr);
			if (state == "tap" || state == "up")
				C4Game::Active().DoKeyboardInput(code, KEYEV_Up, false, false, false, false, nullptr);
			SendLine(fd, "{" + id_prefix + "\"ok\":true,\"name\":" + JsonEscape(name) + ",\"state\":" + JsonEscape(state) + "}");
		}
		else if (cmd == "type")
		{
#ifdef USE_CONSOLE
			SendError(fd, id_prefix, "text typing is not supported in headless builds");
#else
			const std::string text = req.GetString("text");
			if (text.empty())
			{
				SendError(fd, id_prefix, "missing 'text' field");
				return;
			}
			C4GUI::Screen *scr = C4GUI::Screen::GetScreenS();
			if (!scr)
			{
				SendError(fd, id_prefix, "no active GUI screen");
				return;
			}
			size_t accepted = 0;
			for (size_t i = 0; i < text.size(); )
			{
				unsigned char b = static_cast<unsigned char>(text[i]);
				size_t len = 1;
				if ((b & 0xE0) == 0xC0) len = 2;
				else if ((b & 0xF0) == 0xE0) len = 3;
				else if ((b & 0xF8) == 0xF0) len = 4;
				if (i + len > text.size()) len = 1;
				char ch[5] = {};
				std::memcpy(ch, text.data() + i, len);
				if (scr->CharIn(ch)) ++accepted;
				i += len;
			}
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"length\":" << text.size() << ",\"accepted\":" << accepted << "}";
			SendLine(fd, os.str());
#endif
		}
		else if (cmd == "camera")
		{
#ifdef USE_CONSOLE
			SendError(fd, id_prefix, "camera control is not supported in headless builds");
#else
			if (!C4Game::Active().IsRunning)
			{
				SendError(fd, id_prefix, "game is not running");
				return;
			}
			C4Viewport *vp = nullptr;
			if (auto plr_num = req.GetInt("player"))
				vp = C4Application::Instance().Viewports.GetViewport(static_cast<int32_t>(*plr_num));
			else
				vp = C4Application::Instance().Viewports.GetFirstViewport();
			if (!vp)
			{
				SendError(fd, id_prefix, "no active viewport");
				return;
			}
			if (auto z = req.GetDouble("zoom"))
			{
				if (*z <= 0.0 || *z > 32.0)
				{
					SendError(fd, id_prefix, "zoom must be in (0, 32]");
					return;
				}
				vp->SetZoom(static_cast<float>(*z), true);
			}
			if (req.GetBool("follow", false))
			{
				if (!vp->GetPlayerLock())
					vp->TogglePlayerLock();
				vp->AdjustPosition(true);
			}
			else
			{
				std::optional<double> cx = req.GetDouble("x");
				std::optional<double> cy = req.GetDouble("y");
				if (auto obj_num = req.GetInt("obj"))
				{
					C4Object *obj = C4Game::Active().Objects.SafeObjectPointer(static_cast<int32_t>(*obj_num));
					if (!obj || obj->Status != C4OS_NORMAL)
					{
						SendError(fd, id_prefix, "object not found: " + std::to_string(*obj_num));
						return;
					}
					cx = static_cast<double>(obj->GetX());
					cy = static_cast<double>(obj->GetY());
				}
				if (cx || cy)
				{
					if (vp->GetPlayerLock())
						vp->TogglePlayerLock();
					const float z = vp->GetZoom() > 0.0f ? vp->GetZoom() : 1.0f;
					if (cx)
						vp->SetViewX(static_cast<float>(*cx) - static_cast<float>(vp->ViewWdt) / z / 2.0f);
					if (cy)
						vp->SetViewY(static_cast<float>(*cy) - static_cast<float>(vp->ViewHgt) / z / 2.0f);
				}
			}
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true"
			   << ",\"x\":" << vp->GetViewX()
			   << ",\"y\":" << vp->GetViewY()
			   << ",\"cx\":" << vp->GetViewCenterX()
			   << ",\"cy\":" << vp->GetViewCenterY()
			   << ",\"w\":" << vp->ViewWdt
			   << ",\"h\":" << vp->ViewHgt
			   << ",\"zoom\":" << vp->GetZoom()
			   << ",\"player_lock\":" << (vp->GetPlayerLock() ? "true" : "false") << "}";
			SendLine(fd, os.str());
#endif
		}
		else if (cmd == "resize")
		{
			auto w = req.GetInt("width");
			auto h = req.GetInt("height");
			if (!w || !h || *w <= 0 || *h <= 0)
			{
				SendError(fd, id_prefix, "resize requires positive 'width' and 'height'");
				return;
			}
			C4Application::Instance().SetVideoMode(static_cast<int>(*w), static_cast<int>(*h),
			                         C4Config::Active().Graphics.RefreshRate, C4Config::Active().Graphics.Monitor, false);
			C4Application::Instance().SyncVideoMode();
			std::ostringstream os;
			os << "{" << id_prefix << "\"ok\":true,\"width\":" << *w << ",\"height\":" << *h << "}";
			SendLine(fd, os.str());
		}
		else if (cmd == "quit")
		{
			SendLine(fd, "{" + id_prefix + "\"ok\":true,\"quitting\":true}");
			C4Application::Instance().Quit();
		}
		else
		{
			SendError(fd, id_prefix, "unknown command: " + cmd);
		}
	}
};

ServerState &State()
{
	static ServerState s;
	return s;
}

#endif // !OC_PLATFORM_WEB

} // namespace

C4DebugControl &C4DebugControl::Get()
{
	static C4DebugControl instance;
	return instance;
}

C4DebugControl::~C4DebugControl()
{
	Shutdown();
}

void C4DebugControl::SetEndpoint(const std::string &ep)
{
	endpoint = ep;
}

bool C4DebugControl::Start()
{
	if (endpoint.empty()) return true;
#if defined(OC_PLATFORM_WEB)
	Log("ERROR: --control-socket is not supported on WebAssembly builds");
	return false;
#else
	auto &st = State();
	if (st.listen_fd != kInvalidSocket) return true;

	const bool is_tcp = (endpoint.rfind("tcp:", 0) == 0);
#ifdef _WIN32
	if (!is_tcp)
	{
		LogF("ERROR: --control-socket on Windows requires tcp:<host>:<port> (got '%s')", endpoint.c_str());
		return false;
	}
	WSADATA wsa;
	WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

	if (is_tcp)
	{
		std::string addr_port = endpoint.substr(4);
		std::string host = "127.0.0.1";
		std::string port_str = addr_port;
		size_t colon = addr_port.rfind(':');
		if (colon != std::string::npos)
		{
			host = addr_port.substr(0, colon);
			port_str = addr_port.substr(colon + 1);
		}
		int port = std::atoi(port_str.c_str());
		if (port <= 0 || port > 65535)
		{
			LogF("ERROR: --control-socket invalid TCP port in '%s'", endpoint.c_str());
			return false;
		}
		SocketFd fd = socket(AF_INET, SOCK_STREAM, 0);
		if (fd == kInvalidSocket)
		{
			LogF("ERROR: --control-socket socket() failed: %s", strerror(errno));
			return false;
		}
		int reuse = 1;
		setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&reuse), sizeof(reuse));
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(static_cast<uint16_t>(port));
		if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
		{
			LogF("ERROR: --control-socket invalid IPv4 host '%s'", host.c_str());
			CloseSocketFd(fd);
			return false;
		}
		if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
		{
			LogF("ERROR: --control-socket bind(%s) failed: %s", endpoint.c_str(), strerror(errno));
			CloseSocketFd(fd);
			return false;
		}
		if (listen(fd, 8) != 0 || !SetNonBlocking(fd))
		{
			LogF("ERROR: --control-socket listen() failed: %s", strerror(errno));
			CloseSocketFd(fd);
			return false;
		}
		st.listen_fd = fd;
		LogF("OCDEBUG_CONTROL: listening on %s", endpoint.c_str());
		return true;
	}
#ifndef _WIN32
	else
	{
		sockaddr_un addr{};
		if (endpoint.size() >= sizeof(addr.sun_path))
		{
			LogF("ERROR: --control-socket path too long (%zu >= %zu): %s",
			     endpoint.size(), sizeof(addr.sun_path), endpoint.c_str());
			return false;
		}
		unlink(endpoint.c_str());
		SocketFd fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fd == kInvalidSocket)
		{
			LogF("ERROR: --control-socket socket(AF_UNIX) failed: %s", strerror(errno));
			return false;
		}
		addr.sun_family = AF_UNIX;
		std::strncpy(addr.sun_path, endpoint.c_str(), sizeof(addr.sun_path) - 1);
		if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
		{
			LogF("ERROR: --control-socket bind(%s) failed: %s", endpoint.c_str(), strerror(errno));
			CloseSocketFd(fd);
			return false;
		}
		chmod(endpoint.c_str(), 0600);
		if (listen(fd, 8) != 0 || !SetNonBlocking(fd))
		{
			LogF("ERROR: --control-socket listen(%s) failed: %s", endpoint.c_str(), strerror(errno));
			CloseSocketFd(fd);
			unlink(endpoint.c_str());
			return false;
		}
		st.listen_fd = fd;
		st.unix_path = endpoint;
		LogF("OCDEBUG_CONTROL: listening on %s", endpoint.c_str());
		return true;
	}
#else
	return false;
#endif
#endif
}

void C4DebugControl::Shutdown()
{
#if !defined(OC_PLATFORM_WEB)
	auto &st = State();
	for (const auto &req : st.pending_screens)
		st.SendError(req.fd, req.id_prefix, "engine shutting down before screen capture completed");
	st.pending_screens.clear();

	for (const auto &req : st.pending_worlds)
		st.SendError(req.fd, req.id_prefix, "engine shutting down before world capture completed");
	st.pending_worlds.clear();

	if (st.pending_step.active)
	{
		st.SendError(st.pending_step.fd, st.pending_step.id_prefix, "engine shutting down before step completed");
		st.pending_step.active = false;
		st.pending_step.fd = kInvalidSocket;
	}
	if (st.pending_reload.active)
	{
		st.SendError(st.pending_reload.fd, st.pending_reload.id_prefix, "engine shutting down before scenario reload completed");
		st.pending_reload.active = false;
		st.pending_reload.fd = kInvalidSocket;
		st.pending_reload.log_cap.reset();
	}

	for (auto &c : st.clients)
	{
		st.FlushClient(c);
		CloseSocketFd(c.fd);
	}
	st.clients.clear();

	if (st.listen_fd != kInvalidSocket)
	{
		CloseSocketFd(st.listen_fd);
		st.listen_fd = kInvalidSocket;
	}
#ifndef _WIN32
	if (!st.unix_path.empty())
	{
		unlink(st.unix_path.c_str());
		st.unix_path.clear();
	}
#endif
#endif
}

void C4DebugControl::Poll(const char *app_state_name, int32_t render_frame)
{
#if !defined(OC_PLATFORM_WEB)
	auto &st = State();
	st.app_state_name = app_state_name;
	st.render_frame = render_frame;
	if (st.listen_fd == kInvalidSocket) return;

	// Drive and complete pending scenario reload state transitions
	if (st.pending_reload.active)
	{
		const std::string state_str = app_state_name ? app_state_name : "";
		if (state_str == "AfterGame" || state_str == "PreInit" || state_str == "StartGame")
		{
			st.pending_reload.saw_transition = true;
			if (state_str == "PreInit" || state_str == "StartGame")
			{
				if (C4Game::Active().PlayerFilenames.empty() && !st.pending_reload.saved_players.empty())
					C4Game::Active().PlayerFilenames = st.pending_reload.saved_players;
				if (C4Game::Active().DefinitionFilenames.empty() && !st.pending_reload.saved_defs.empty())
					C4Game::Active().DefinitionFilenames = st.pending_reload.saved_defs;
			}
			C4Application::Instance().NextTick();
		}
		else if (st.pending_reload.saw_transition && state_str == "Game" && C4Game::Active().IsRunning)
		{
			if (st.pending_reload.pause_after)
				C4Game::Active().Pause();
			else if (C4Game::Active().IsPaused())
				C4Game::Active().Unpause();
			LogDelta delta = st.pending_reload.log_cap ? st.pending_reload.log_cap->Finish() : LogDelta{};
			std::ostringstream os;
			os << "{" << st.pending_reload.id_prefix
			   << "\"ok\":true,\"kind\":\"scenario\""
			   << ",\"target\":" << JsonEscape(C4Game::Active().ScenarioFilename)
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << ",\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
			   << ",\"players\":" << C4Game::Active().Players.GetCount()
			   << ",\"objects\":" << C4Game::Active().Objects.ObjectCount();
			if (!delta.errors.empty())
				os << ",\"errors\":" << JsonStringArray(delta.errors);
			if (!delta.warnings.empty())
				os << ",\"warnings\":" << JsonStringArray(delta.warnings);
			os << "}";
			SocketFd rfd = st.pending_reload.fd;
			st.pending_reload.active = false;
			st.pending_reload.fd = kInvalidSocket;
			st.pending_reload.log_cap.reset();
			if (rfd != kInvalidSocket)
				st.SendLine(rfd, os.str());
		}
		else if (st.pending_reload.saw_transition && (state_str == "Startup" || state_str == "Quit"))
		{
			LogDelta delta = st.pending_reload.log_cap ? st.pending_reload.log_cap->Finish() : LogDelta{};
			std::ostringstream os;
			os << "{" << st.pending_reload.id_prefix
			   << "\"ok\":false,\"kind\":\"scenario\""
			   << ",\"target\":" << JsonEscape(st.pending_reload.target)
			   << ",\"error\":" << JsonEscape(delta.errors.empty() ? "scenario reload failed" : delta.errors.front());
			if (!delta.errors.empty())
				os << ",\"errors\":" << JsonStringArray(delta.errors);
			if (!delta.warnings.empty())
				os << ",\"warnings\":" << JsonStringArray(delta.warnings);
			os << "}";
			SocketFd rfd = st.pending_reload.fd;
			st.pending_reload.active = false;
			st.pending_reload.fd = kInvalidSocket;
			st.pending_reload.log_cap.reset();
			if (rfd != kInvalidSocket)
				st.SendLine(rfd, os.str());
		}
	}

	// Accept any pending connections
	while (true)
	{
		SocketFd cfd = accept(st.listen_fd, nullptr, nullptr);
		if (cfd == kInvalidSocket) break;
		if (!SetNonBlocking(cfd))
		{
			CloseSocketFd(cfd);
			continue;
		}
#ifdef __APPLE__
		int nosigpipe = 1;
		setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &nosigpipe, sizeof(nosigpipe));
#endif
		st.clients.push_back({cfd, {}, {}, false});
	}

	// Read/write existing clients
	char buf[4096];
	for (size_t i = 0; i < st.clients.size(); )
	{
		bool alive = true;
		while (true)
		{
#ifdef _WIN32
			int n = recv(st.clients[i].fd, buf, static_cast<int>(sizeof(buf)), 0);
#else
			ssize_t n = recv(st.clients[i].fd, buf, sizeof(buf), 0);
#endif
			if (n > 0)
			{
				st.clients[i].read_buf.append(buf, static_cast<size_t>(n));
				// Prevent unbounded memory growth from malformed input without newline
				if (st.clients[i].read_buf.size() > 1024 * 1024)
				{
					st.SendError(st.clients[i].fd, {}, "request line exceeds 1MB limit");
					alive = false;
					break;
				}
			}
			else if (n == 0)
			{
				// Peer closed write side; process any remaining complete lines first
				st.clients[i].close_after_write = true;
				break;
			}
			else
			{
				if (!WouldBlock()) alive = false;
				break;
			}
		}

		if (alive)
		{
			SocketFd cfd = st.clients[i].fd;
			size_t nl;
			while ((nl = st.clients[i].read_buf.find('\n')) != std::string::npos)
			{
				std::string line = st.clients[i].read_buf.substr(0, nl);
				st.clients[i].read_buf.erase(0, nl + 1);
				if (!line.empty() && line.back() == '\r') line.pop_back();
				if (!line.empty())
				{
					st.HandleCommand(cfd, line);
					// Quit can call Shutdown(), which already closed and removed every client.
					if (i >= st.clients.size() || st.clients[i].fd != cfd)
						return;
				}
			}
		}

		if (alive && !st.FlushClient(st.clients[i]))
			alive = false;

		// Close client once write_buf is drained if peer shut down and has no pending deferred ops
		if (alive && st.clients[i].close_after_write && st.clients[i].write_buf.empty())
		{
			SocketFd cfd = st.clients[i].fd;
			bool has_pending = (st.pending_step.active && st.pending_step.fd == cfd)
				|| (st.pending_reload.active && st.pending_reload.fd == cfd);
			for (const auto &r : st.pending_screens) if (r.fd == cfd) has_pending = true;
			for (const auto &r : st.pending_worlds) if (r.fd == cfd) has_pending = true;
			if (!has_pending) alive = false;
		}

		if (!alive)
			st.CloseClient(i);
		else
			++i;
	}
#endif
}

void C4DebugControl::OnAfterGameTick()
{
#if !defined(OC_PLATFORM_WEB)
	auto &st = State();
	if (!st.pending_step.active) return;

	if (!C4Game::Active().IsRunning)
	{
		st.SendError(st.pending_step.fd, st.pending_step.id_prefix, "game stopped during step");
		st.pending_step.active = false;
		st.pending_step.fd = kInvalidSocket;
		return;
	}

	if (C4Game::Active().Clock.FrameCounter >= st.pending_step.target_frame || C4Game::Active().GameOver)
	{
		C4Game::Active().Pause();
		std::ostringstream os;
		os << "{" << st.pending_step.id_prefix
		   << "\"ok\":true"
		   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
		   << ",\"paused\":" << (C4Game::Active().IsPaused() ? "true" : "false")
		   << ",\"game_over\":" << (C4Game::Active().GameOver ? "true" : "false")
		   << "}";
		SocketFd fd = st.pending_step.fd;
		st.pending_step.active = false;
		st.pending_step.fd = kInvalidSocket;
		st.SendLine(fd, os.str());
	}
	else
	{
		// Keep stepping rapidly without waiting for real-time tick delay
		C4Application::Instance().NextTick();
	}
#endif
}

void C4DebugControl::OnBeforePageFlip(C4Surface *surface, int32_t render_frame)
{
#if !defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
	auto &st = State();
	st.render_frame = render_frame;
	if (st.pending_screens.empty() || !surface) return;

	auto pending = std::move(st.pending_screens);
	st.pending_screens.clear();
	for (const auto &req : pending)
	{
		CPNGFile::WaitForSaves();
		bool ok = surface->SavePNG(req.path.c_str(), false, false, true);
		CPNGFile::WaitForSaves();
		bool exists = ok && FileExists(req.path.c_str());
		if (exists)
		{
			std::ostringstream os;
			os << "{" << req.id_prefix
			   << "\"ok\":true"
			   << ",\"path\":" << JsonEscape(req.path)
			   << ",\"width\":" << surface->Wdt
			   << ",\"height\":" << surface->Hgt
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << ",\"render_frame\":" << render_frame
			   << "}";
			st.SendLine(req.fd, os.str());
		}
		else
		{
			st.SendError(req.fd, req.id_prefix, "failed to save screen PNG: " + req.path);
		}
	}
#else
	(void)surface;
	(void)render_frame;
#endif
}

void C4DebugControl::OnAfterDraw()
{
#if !defined(OC_PLATFORM_WEB) && !defined(USE_CONSOLE)
	auto &st = State();
	if (st.pending_worlds.empty() || C4Application::Instance().isEditor || !C4Game::Active().IsRunning) return;

	auto pending = std::move(st.pending_worlds);
	st.pending_worlds.clear();
	for (const auto &req : pending)
	{
		CPNGFile::WaitForSaves();
		bool ok = C4Application::Instance().GraphicsSystem.DoSaveScreenshot(true, req.path.c_str(), req.zoom);
		CPNGFile::WaitForSaves();
		bool exists = ok && FileExists(req.path.c_str());
		if (exists)
		{
			std::ostringstream os;
			os << "{" << req.id_prefix
			   << "\"ok\":true"
			   << ",\"path\":" << JsonEscape(req.path)
			   << ",\"zoom\":" << req.zoom
			   << ",\"frame\":" << C4Game::Active().Clock.FrameCounter
			   << "}";
			st.SendLine(req.fd, os.str());
		}
		else
		{
			st.SendError(req.fd, req.id_prefix, "failed to save world PNG: " + req.path);
		}
	}
#endif
}
