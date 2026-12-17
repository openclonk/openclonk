/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2006-2009, RedWolf Design GmbH, http://www.clonk.de/
 * Copyright (c) 2009-2017, The OpenClonk Team and contributors
 *
 * Distributed under the terms of the ISC license; see accompanying file
 * "COPYING" for details.
 *
 * "Clonk" is a registered trademark of Matthes Bender, used with permission.
 * See accompanying file "TRADEMARK" for details.
 *
 * To redistribute this file separately, substitute the full license texts
 * for the above references.
 */
 // Screen for mod handling

#include "C4Include.h"
#include "platform/C4KeyCodes.h"
#include "config/C4Config.h"
#include "c4group/C4Language.h"
#include "gui/C4StartupModsDlg.h"

#include "C4Version.h"
#include "lib/SHA1.h"
#include "game/C4Application.h"
#include "gui/C4UpdateDlg.h"
#include "game/C4Game.h"
#include "graphics/C4GraphicsResource.h"
#include "graphics/C4Draw.h"
#include "network/C4HTTP.h"

#include <tinyxml2.h>

#include <fstream>
#include <sstream>
#include <regex>

using tinyxml2::XMLElement;

// TinyXML, which this code used before, collapsed whitespace in text by default
static constexpr tinyxml2::Whitespace WhitespaceMode = tinyxml2::COLLAPSE_WHITESPACE;

// Used to parse values of subelements from an XML element.
std::string getSafeStringValue(const XMLElement *xml, const char *childName, std::string fallback = "", bool isAttribute = false)
{
	if (xml == nullptr) return fallback;
	if (isAttribute)
	{
		const char * value = xml->Attribute(childName);
		if (value == nullptr)
			return fallback;
		return{ value };
	}
	const XMLElement *child = xml->FirstChildElement(childName);
	if (child == nullptr) return fallback;
	const char *nodeText = child->GetText();
	if (nodeText == nullptr) return fallback;
	const std::string value(nodeText);
	if (!value.empty()) return value;
	return fallback;
};

ModXMLData::ModXMLData(const XMLElement *xml, Source source)
{

	// Remember whether the loaded the element from a local file / overview, because we
	// then still have to do a query if we want to update.
	this->source = source;
	// It is possible to instantiate this without valid XML.
	if (xml == nullptr)
	{
		metadataMissing = true;
		return;
	}
	// Remember the XML element in case we need to write it to a file later.
	tinyxml2::XMLPrinter printer;
	xml->Accept(&printer);
	originalXML = printer.CStr();
	id = getSafeStringValue(xml, "id", "");
	title = getSafeStringValue(xml, "title", "");
	// Some titles on the server start with a space.
	title.erase(0, title.find_first_not_of(' '));
	assert(IsValidUtf8(title.c_str()));
	author = getSafeStringValue(xml, "author", "");
	updatedAt = getSafeStringValue(xml, "updatedAt", "");
	slug = getSafeStringValue(xml, "slug", title);
	assert(IsValidUtf8(slug.c_str()));
	description = getSafeStringValue(xml, "description");
	assert(IsValidUtf8(description.c_str()));
	longDescription = getSafeStringValue(xml, "long_description");
	if (!description.empty())
	{
		const bool descriptionNeedsCut = description.size() > 150;
		if (descriptionNeedsCut)
		{
			// Find a cutoff that is not inside a UTF-8 character.
			std::string::size_type characterCount{ 0 };
			for (const char* c = description.data(); *c != '\0';)
			{
				const uint8_t val = *c;
				if (val <= 127)
				{
					c += 1;
				}
				else
				{
					GetNextUTF8Character(&c);
				}
				characterCount += 1;

				const bool shouldCutHere = characterCount >= 150;
				if (shouldCutHere)
				{
					uint32_t byteDifference = c - description.data();
					description.resize(byteDifference);
					break;
				}
			}
		}
	}
	assert(IsValidUtf8(description.c_str()));
	// Additional meta-information.

	const XMLElement* dependencies_node = xml->FirstChildElement("dependencies");
	if (dependencies_node != nullptr)
		for (const XMLElement *node = dependencies_node->FirstChildElement("item"); node != nullptr; node = node->NextSiblingElement("item"))
		{
			const char *depID = node->GetText();
			if (depID != nullptr)
				dependencies.push_back(depID);
		}

	const XMLElement* tags_node = xml->FirstChildElement("tags");
	if (tags_node != nullptr)
		for (const XMLElement *node = tags_node->FirstChildElement("item"); node != nullptr; node = node->NextSiblingElement("item"))
		{
			// An empty <item/> has no text
			const char *tag = node->GetText();
			if (tag != nullptr && *tag != '\0')
				tags.push_back(tag);
		}

	const XMLElement* files_node = xml->FirstChildElement("files");
	if (files_node != nullptr)
		for (const XMLElement *filenode = files_node->FirstChildElement("item"); filenode != nullptr; filenode = filenode->NextSiblingElement("item"))
		{
			const std::string handle = getSafeStringValue(filenode, "id", "");
			const std::string name = getSafeStringValue(filenode, "filename", "");
			const std::string lengthString = getSafeStringValue(filenode, "length", "");

			const std::string hashSHA1 = getSafeStringValue(filenode, "sha1", "");

			if (handle.empty() || name.empty() || lengthString.empty()) continue;
			size_t length{ 0 };

			try
			{
				length = std::stoi(lengthString);
			}
			catch (...)
			{
				continue;
			}
		 
			files.emplace_back(FileInfo{ handle, length, name, hashSHA1 });
		}
}

ModXMLData::~ModXMLData() = default;

// ----------- C4StartupModsListEntry -----------------------------------------------------------------------

namespace
{
	// colors of the mods screen; it uses the dark panels of the form style
	const uint32_t ModsMutedClr = 0x8cffebc8;      // author, dates
	const uint32_t ModsInstalledClr = 0xff8fd47f;  // "installed"
	const uint32_t ModsUpdateClr = 0xffffc85a;     // "update available"
	const uint32_t ModsPanelBGClr = 0x9f000000;    // background of the panels
	const uint32_t ModsTabBGClr = 0x50000000;      // background of an inactive tab

	// Date part of an ISO 8601 time.
	std::string GetDate(const std::string &isoTime)
	{
		const std::string::size_type dateEnd = isoTime.find('T');
		if (dateEnd == std::string::npos) return isoTime;
		return isoTime.substr(0, dateEnd);
	}

	// Text from the server shown in labels with markup: make the characters that markup reacts to
	// (line breaks with '|', tags with '<', images with '{{') appear as themselves instead.
	std::string NoMarkup(std::string text)
	{
		for (auto &c : text)
		{
			if (c == '|') c = '/';
			else if (c == '<') c = '(';
			else if (c == '>') c = ')';
		}
		std::string::size_type pos;
		while ((pos = text.find("{{")) != std::string::npos) text.replace(pos, 2, "{ {");
		return text;
	}

	std::string ColorText(const std::string &text, uint32_t clr)
	{
		return FormatString("<c %x>", clr) + text + "</c>";
	}

	// Cut a text without markup so it fits the width, ending it with "...".
	std::string FitText(CStdFont &font, std::string text, int32_t width)
	{
		int32_t w = 0, h = 0;
		font.GetTextExtent(text.c_str(), w, h, false);
		if (w <= width) return text;
		while (!text.empty())
		{
			// remove one (possibly multi-byte) character: its continuation bytes, then its first byte
			while (!text.empty() && (static_cast<uint8_t>(text.back()) & 0xc0) == 0x80) text.pop_back();
			if (!text.empty()) text.pop_back();
			font.GetTextExtent((text + "...").c_str(), w, h, false);
			if (w <= width) return text + "...";
		}
		return text;
	}
}

C4StartupModsListEntry::C4StartupModsListEntry(C4GUI::ListBox *pForListBox, C4GUI::Element *pInsertBefore, C4StartupModsDlg *pModsDlg)
{
	CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
	const int32_t iLineHgt = font.GetLineHeight();
	const int32_t iHeight = iLineHgt + 12;
	const int32_t iIconSize = iLineHgt + 2;
	pIcon = new C4GUI::Icon(C4Rect(6, (iHeight - iIconSize) / 2, iIconSize, iIconSize), C4GUI::Ico_None);
	AddElement(pIcon);
	pTitleLbl = new C4GUI::Label("", C4Rect(0, 0, 10, iLineHgt), ALeft, 0xffffffff, &font, false, false, true);
	AddElement(pTitleLbl);
	pRightLbl = new C4GUI::Label("", C4Rect(0, 0, 10, iLineHgt), ARight, 0xffffffff, &font, false, false, true);
	AddElement(pRightLbl);
	pDateLbl = new C4GUI::Label("", C4Rect(0, 0, 10, iLineHgt), ARight, ModsMutedClr, &font, false, false, false);
	AddElement(pDateLbl);
	pMultiplayerIcon = new C4GUI::Icon(C4Rect(0, 0, iLineHgt, iLineHgt), C4GUI::Ico_None);
	AddElement(pMultiplayerIcon);
	pCompatIcon = new C4GUI::Icon(C4Rect(0, 0, iLineHgt, iLineHgt), C4GUI::Ico_None);
	AddElement(pCompatIcon);
	pInfoLbl = new C4GUI::Label("", C4Rect(0, 0, 10, iLineHgt), ALeft, ModsMutedClr, &font, false, false, true);
	AddElement(pInfoLbl);
	SetBounds(C4Rect(0, 0, 10, iHeight));
	// add to listbox (will get resized horizontally and moved)
	pForListBox->InsertElement(this, pInsertBefore);
	UpdateText();
}

C4StartupModsListEntry::~C4StartupModsListEntry() = default;

void C4StartupModsListEntry::FromXML(const XMLElement *xml, ModXMLData::Source source, std::string fallbackID, std::string fallbackName)
{
	modXMLData = std::make_unique<ModXMLData>(xml, source);
	if (modXMLData->id.empty()) modXMLData->id = fallbackID;
	if (modXMLData->title.empty()) modXMLData->title = fallbackName;

	for (auto &tag : modXMLData->tags)
	{
		if (tag == ".scenario")
		{
			defaultIcon = C4GUI::Icons::Ico_Gfx;
			break;
		}
		if (tag == ".objects")
			defaultIcon = C4GUI::Icons::Ico_Definition;
	}
	pIcon->SetIcon(defaultIcon);
	UpdateText();
}

void C4StartupModsListEntry::MakeInfoEntry()
{
	isInfoEntry = true;

	const_cast<C4Facet &>(reinterpret_cast<const C4Facet &>(pIcon->GetFacet()))
		= (const C4Facet &)C4Startup::Get()->Graphics.fctNetGetRef;
	pIcon->SetAnimated(true, 1);
	isPageEntry = false;

	sTitleText = LoadResStr("IDS_MODS_SEARCHING");
	sInfoText.clear();
	UpdateText();
}

void C4StartupModsListEntry::OnNoResultsFound()
{
	pIcon->SetAnimated(false, 1);
	sTitleText = LoadResStr("IDS_MODS_SEARCH_NORESULTS");
	sInfoText.clear();
	UpdateText();
}

void C4StartupModsListEntry::ShowPageInfo(int page, int totalPages, int totalResults)
{
	pIcon->SetAnimated(false, 1);
	sTitleText = LoadResStr("IDS_MODS_SEARCH_NEXTPAGE");
	isPageEntry = true;
	sInfoText = FormatString(LoadResStr("IDS_MODS_SEARCH_NEXTPAGE_DESC"), page, totalPages, totalResults);
	UpdateText();
}

void C4StartupModsListEntry::OnError(std::string message)
{
	pIcon->SetAnimated(false, 1);
	sTitleText = LoadResStr("IDS_MODS_SEARCH_ERROR");
	sInfoText = message;
	UpdateText();
}

void C4StartupModsListEntry::DrawElement(C4TargetFacet &cgo)
{
	C4GUI::Window::DrawElement(cgo);
	// line between the rows
	const float x0 = cgo.TargetX + rcBounds.x, y0 = cgo.TargetY + rcBounds.y + rcBounds.Hgt - 1;
	C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, rcBounds.Wdt, 1, C4GUI_FormRowLineClr, C4GUI_FormRowLineClr, C4GUI_FormRowLineClr, C4GUI_FormRowLineClr, nullptr);
}

void C4StartupModsListEntry::UpdateInstalledState(const C4StartupModsLocalModDiscovery::ModsInfo *modInfo, const std::string &onlineUpdatedAt)
{
	if (isInfoEntry) return;

	if (modInfo == nullptr && !IsLoadedFromLocal())
		state = State::NotInstalled;
	else
	{
		// The installed version is older if the server got a later upload.
		const std::string installedUpdatedAt = modInfo ? modInfo->updatedAt : modXMLData->updatedAt;
		if (!installedUpdatedAt.empty() && !onlineUpdatedAt.empty() && onlineUpdatedAt > installedUpdatedAt)
			state = State::UpdateAvailable;
		else
			state = State::Installed;
	}
	UpdateText();
}

int32_t C4StartupModsListEntry::GetDesiredHeight() const
{
	const int32_t iLineHgt = C4Application::Instance().GraphicsResource.TextFont.GetLineHeight();
	return (isInfoEntry && !sInfoText.empty()) ? 2 * iLineHgt + 12 : iLineHgt + 12;
}

void C4StartupModsListEntry::UpdateOwnPos()
{
	C4GUI::Window::UpdateOwnPos();
	LayoutLabels();
}

void C4StartupModsListEntry::UpdateText()
{
	const int32_t iHeight = GetDesiredHeight();
	if (rcBounds.Hgt != iHeight)
	{
		rcBounds.Hgt = iHeight;
		UpdateSize(); // lays out the labels
	}
	else
		LayoutLabels();
}

void C4StartupModsListEntry::LayoutLabels()
{
	// called during construction
	if (!pInfoLbl) return;
	CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
	const int32_t iLineHgt = font.GetLineHeight();
	const C4Rect rcIcon = pIcon->GetBounds();
	const int32_t x = rcIcon.x + rcIcon.Wdt + 8, right = rcBounds.Wdt - 8;

	const bool fModRow = !isInfoEntry && modXMLData;
	const int32_t y_mid = (rcBounds.Hgt - iLineHgt) / 2;
	std::string title = sTitleText, state_text;
	int32_t title_right = right;
	if (fModRow)
	{
		// columns from the right: date, two icon slots (multiplayer, compatibility), state
		int32_t date_wdt = 0, h = 0;
		font.GetTextExtent("0000-00-00", date_wdt, h, false);
		const int32_t date_x = right - date_wdt;
		pDateLbl->SetBounds(C4Rect(date_x, y_mid, date_wdt, iLineHgt));
		pDateLbl->SetText(GetDate(modXMLData->updatedAt).c_str(), false);
		const int32_t icon_size = iLineHgt;
		const int32_t compat_x = date_x - 12 - icon_size, mp_x = compat_x - 4 - icon_size;
		const int32_t icon_y = (rcBounds.Hgt - icon_size) / 2;
		pMultiplayerIcon->SetBounds(C4Rect(mp_x, icon_y, icon_size, icon_size));
		pMultiplayerIcon->SetIcon(HasTag("multiplayer") ? C4GUI::Ico_Team : C4GUI::Ico_None);
		pMultiplayerIcon->SetToolTip(HasTag("multiplayer") ? LoadResStr("IDS_MODS_TAGS_MULTIPLAYER") : nullptr);
		pCompatIcon->SetBounds(C4Rect(compat_x, icon_y, icon_size, icon_size));
		pCompatIcon->SetIcon(IsIncompatible() ? C4GUI::Ico_Error : C4GUI::Ico_None);
		pCompatIcon->SetToolTip(IsIncompatible() ? FormatString(LoadResStr("IDS_MODS_TAG_INCOMPATIBLE"), static_cast<int>(C4XVER1)).c_str() : nullptr);
		int32_t state_right = mp_x - 10;
		if (state == State::UpdateAvailable)
			state_text = ColorText(LoadResStr("IDS_MODS_UPDATEAVAILABLE"), ModsUpdateClr);
		else if (state == State::Installed && !IsLoadedFromLocal()) // all entries on the installed tab are installed
			state_text = ColorText(LoadResStr("IDS_MODS_INSTALLED"), ModsInstalledClr);
		int32_t state_wdt = 0;
		if (!state_text.empty()) font.GetTextExtent(state_text.c_str(), state_wdt, h, true);
		pRightLbl->SetBounds(C4Rect(x, y_mid, std::max<int32_t>(1, state_right - x), iLineHgt));
		title_right = state_text.empty() ? state_right : state_right - state_wdt - 16;
		// title and author, cut to the space that is left
		const int32_t avail = std::max<int32_t>(10, title_right - x);
		const std::string name = modXMLData->title.empty() ? "???" : NoMarkup(modXMLData->title);
		const std::string by = modXMLData->author.empty() ? "" : FormatString(LoadResStr("IDS_MODS_BYAUTHOR"), NoMarkup(modXMLData->author).c_str());
		int32_t name_wdt = 0;
		font.GetTextExtent(name.c_str(), name_wdt, h, false);
		if (name_wdt >= avail)
			title = FitText(font, name, avail);
		else if (by.empty())
			title = name;
		else
			title = name + "  " + ColorText(FitText(font, by, avail - name_wdt - 12), ModsMutedClr);
	}
	else
	{
		pDateLbl->SetText("", false);
		pMultiplayerIcon->SetIcon(C4GUI::Ico_None);
		pCompatIcon->SetIcon(C4GUI::Ico_None);
		pRightLbl->SetBounds(C4Rect(x, y_mid, std::max<int32_t>(1, right - x), iLineHgt));
	}

	const bool two_lines = isInfoEntry && !sInfoText.empty();
	const int32_t y = two_lines ? 6 : y_mid;
	pTitleLbl->SetBounds(C4Rect(x, y, std::max<int32_t>(1, title_right - x), iLineHgt));
	pTitleLbl->SetText(title.c_str(), false);
	pRightLbl->SetText(state_text.c_str(), false);
	pInfoLbl->SetBounds(C4Rect(x, y + iLineHgt, std::max<int32_t>(1, right - x), iLineHgt));
	pInfoLbl->SetText(two_lines ? sInfoText.c_str() : "", false);
	pIcon->SetBounds(C4Rect(rcIcon.x, (rcBounds.Hgt - rcIcon.Hgt) / 2, rcIcon.Wdt, rcIcon.Hgt));
}

bool C4StartupModsListEntry::HasTag(const char *szTag) const
{
	if (!modXMLData) return false;
	for (auto &tag : modXMLData->tags)
		if (tag == szTag) return true;
	return false;
}

bool C4StartupModsListEntry::IsIncompatible() const
{
	// mods without metadata are unknown, not incompatible
	if (!modXMLData || modXMLData->metadataMissing) return false;
	return !HasTag(C4StartupModsDlg::GetOpenClonkVersionStringTag().c_str());
}

std::string C4StartupModsListEntry::GetOtherTagsText() const
{
	const std::string versionTag = C4StartupModsDlg::GetOpenClonkVersionStringTag();
	std::string other;
	for (auto &tag : GetModXMLData().tags)
	{
		if (tag.empty() || tag.front() == '.' || tag == "multiplayer" || tag == versionTag) continue;
		other += (other.empty() ? "" : ", ") + NoMarkup(tag);
	}
	return other;
}

std::string C4StartupModsLocalModDiscovery::ReadInstalledUpdatedAt(const std::string &path)
{
	std::ifstream metadata(path + DirectorySeparator + "resource.xml", std::ifstream::in);
	if (!metadata.good()) return "";
	std::stringstream stream;
	stream << metadata.rdbuf();
	const std::string text = stream.str();
	tinyxml2::XMLDocument xmlDocument(true, WhitespaceMode);
	xmlDocument.Parse(text.c_str(), text.size());
	if (xmlDocument.Error() || !xmlDocument.RootElement()) return "";
	return getSafeStringValue(xmlDocument.RootElement(), "updatedAt", "");
}

void C4StartupModsLocalModDiscovery::Execute()
{
	assert(!discoveryFinished);
	discoveryFinishedEvent.Reset();

	ExecuteDiscovery();

	discoveryFinished = true;
	discoveryFinishedEvent.Set();

	parent->QueueSyncWithDiscovery();

	StdThread::SignalStop();
}

void C4StartupModsLocalModDiscovery::ExecuteDiscovery()
{
	// Check the mods directory for existing files.
	const std::string path = std::string(C4Config::Active().General.UserDataPath) + "mods";
	for (DirectoryIterator iter(path.c_str()); *iter; ++iter)
	{
		const std::string filename(*iter);
		
		// No folder?
		if (!DirectoryExists(filename.c_str())) continue;

		const size_t lastSeparaterPosition = filename.find_last_of(DirectorySeparator);
		if (lastSeparaterPosition == std::string::npos) continue;
		const std::string leaf = filename.substr(lastSeparaterPosition + 1);
		// The leaf is prefixed with "<item ID>_" if it's a mod directory.
		const size_t idSeparatorPosition = leaf.find_first_of("_");
		if (idSeparatorPosition == std::string::npos) continue;
		const std::string id = leaf.substr(0, idSeparatorPosition);
		if (id.empty()) continue;
		const std::string name = leaf.substr(idSeparatorPosition + 1);
		AddMod(id, filename, name);
	}
}

C4StartupModsDownloader::C4StartupModsDownloader(C4StartupModsDlg *parent, const C4StartupModsListEntry *entry) : CStdTimerProc(30)
{
	this->parent = parent;

	if (entry != nullptr)
		items.emplace_back(std::make_unique<ModInfo>(entry));

	// Register timer.
	C4Application::Instance().Add(this);
}

void C4StartupModsDownloader::AddModToQueue(std::string modID, std::string name)
{
	// Not if already contained.
	for (auto &mod : items)
		if (mod->modID == modID) return;
	items.emplace_back(std::make_unique<ModInfo>(modID, name));
}

C4StartupModsDownloader::~C4StartupModsDownloader()
{
	CStdLock lock(&guiThreadResponse);
	C4Application::Instance().Remove(this);
	CancelRequest();
}

C4GUI::ProgressDialog * C4StartupModsDownloader::GetProgressDialog()
{
	if (!progressDialog)
	{
		progressDialog = new C4GUI::ProgressDialog("", LoadResStr("IDS_MODS_SEARCHING"), 100, 0, C4GUI::Icons::Ico_Save);
		parent->GetScreen()->ShowRemoveDlg(progressDialog);
		progressDialog->SetDelOnClose(false);
	}
	return progressDialog;
}

void C4StartupModsDownloader::CancelRequest()
{
	for (auto & mod : items)
		mod->CancelRequest();
	items.resize(0);

	if (postMetadataClient.get())
	{
		C4Application::Instance().InteractiveThread.RemoveProc(postMetadataClient.get());
		postMetadataClient.reset();
	}

	if (progressDialog)
		progressDialog->Close(true);
	delete progressDialog;
	progressDialog = nullptr;

	progressCallback = nullptr;
	metadataQueriedForModIdx = -1;
}

void C4StartupModsDownloader::OnConfirmInstallation(C4GUI::Element *element)
{
	CStdLock lock(&guiThreadResponse);

	assert(!items.empty());
#ifndef NDEBUG
	bool hasFile = false;
	for (auto & item : items)
		if (!item->files.empty()) hasFile = true;
	assert(hasFile);
#endif

	GetProgressDialog()->SetTitle(LoadResStr("IDS_MODS_INSTALLANDDOWNLOAD"));
	GetProgressDialog()->SetMessage("");
	GetProgressDialog()->SetProgress(0);
	GetProgressDialog()->SetVisibility(true);

	progressCallback = std::bind(&C4StartupModsDownloader::ExecuteCheckDownloadProgress, this);
}

C4StartupModsDownloader::ModInfo::ModInfo() : localDiscoveryCheck(*this) {}

C4StartupModsDownloader::ModInfo::ModInfo(const C4StartupModsListEntry *entry) : ModInfo()
{
	FromXMLData(entry->GetModXMLData());
}

C4StartupModsDownloader::ModInfo::ModInfo(std::string modID, std::string name) : ModInfo()
{
	Clear();
	this->modID = modID;
	this->name = name;
	this->hasOnlyIncompleteInformation = true;
}

C4StartupModsDownloader::ModInfo::~ModInfo()
{
	Clear();
}

void C4StartupModsDownloader::ModInfo::FromXMLData(const ModXMLData &xmlData)
{
	Clear();
	modID = xmlData.id;
	name = xmlData.title;
	slug = xmlData.slug;
	dependencies = xmlData.dependencies;
	originalXML = xmlData.originalXML;
	hasOnlyIncompleteInformation = xmlData.requiresUpdate();

	for (const auto & fileInfo : xmlData.files)
	{
		files.emplace_back(ModInfo::FileInfo{ fileInfo.handle, fileInfo.name, fileInfo.size, fileInfo.sha1 });
		requiredFilenames.insert(fileInfo.name);
	}
}

void C4StartupModsDownloader::ModInfo::Clear()
{
	CancelRequest();
	files.resize(0);
	requiredFilenames.clear();
	downloadedBytes = totalBytes = 0;
	originalXML.clear();
}

void C4StartupModsDownloader::ModInfo::CancelRequest()
{
	if (!postClient.get()) return;
	C4Application::Instance().InteractiveThread.RemoveProc(postClient.get());
	postClient.reset();
}

bool C4StartupModsDownloader::ModInfo::StoreMetadata(const std::string &path)
{
	if (originalXML.empty()) return false;
	std::ofstream metadata(path + DirectorySeparator + "resource.xml", std::ios::binary);
	metadata << originalXML;
	metadata.close();
	return metadata.good();
}

std::string C4StartupModsDownloader::ModInfo::GetPath()
{
	return std::string(C4Config::Active().General.UserDataPath) + "mods" + DirectorySeparator + \
		modID + "_" + slug;
}

void C4StartupModsDownloader::ModInfo::CheckProgress()
{
	// Determining success or starting a new download.
	if (HasError()) return;
	if (files.empty())
		successful = true;
	if (successful) return;

	if (postClient.get() == nullptr) // Start new file?
	{
		postClient = std::make_unique<C4HTTPClient>();

		if (!postClient->Init() || !postClient->SetServer((C4StartupModsDlg::GetBaseServerURL() + "files/" + files.back().handle).c_str()))
		{
			assert(false);
			return;
		}
		postClient->SetExpectedResponseType(C4HTTPClient::ResponseType::NoPreference);

		// Do the actual request.
		postClient->SetNotify(&C4Application::Instance().InteractiveThread);
		C4Application::Instance().InteractiveThread.AddProc(postClient.get());
		postClient->Query(nullptr, true); // Empty query for binary data.
	}

	// Update progress bar.
	// And add the expected size of all remaining and finished files.
	downloadedBytes = postClient->getDownloadedSize() + totalSuccesfullyDownloadedBytes;
	totalBytes = totalSuccesfullyDownloadedBytes;
	for (const auto &file : files)
		totalBytes += file.size;

	if (!postClient->isBusy())
	{
		if (!postClient->isSuccess())
		{
			errorMessage = std::string(LoadResStr("IDS_MODS_NOINSTALL_CONNECTIONFAIL")) + postClient->GetError();
			CancelRequest();
			return;
		}
		else
		{
			const std::string path = GetPath();
			if (!CreatePath(path))
			{
				errorMessage = LoadResStr("IDS_MODS_NOINSTALL_CREATEDIR");
				CancelRequest();
				return;
			}

			std::ofstream os(path + DirectorySeparator + files.back().name, std::iostream::out | std::iostream::binary);
			if (!os.good())
			{
				errorMessage = LoadResStr("IDS_MODS_NOINSTALL_CREATEFILE");
				CancelRequest();
				return;
			}

			const auto newDownloadedBytes = postClient->getDownloadedSize();;
			totalSuccesfullyDownloadedBytes += newDownloadedBytes;
			os.write(static_cast<const char*>(postClient->getResultBin().getData()), newDownloadedBytes);
			os.close();

			CancelRequest();
			
			files.pop_back();
			if (files.empty())
			{
				// Write mod metadata to info file
				if (StoreMetadata(path))
				{
					successful = true;

					// Now clean up all files that don't belong to this mod.
					// This can be necessary if e.g. filenames change over updates.
					for (DirectoryIterator iter(path.c_str()); *iter; ++iter)
					{
						const std::string filename(*iter);
						// No folders.
						if (DirectoryExists(filename.c_str())) continue;
						// Safety: touch only a special set of file endings.
						const std::string::size_type typeIndex = filename.rfind(".");
						if (typeIndex == std::string::npos) continue;
						const std::string ending(filename.substr(typeIndex + 1));
						if (ending != "ocd" && ending != "ocf" && ending != "ocs") continue;
						// In the required files anyway?
						const std::string::size_type leafIndex = filename.rfind(DirectorySeparator);
						std::string leaf(filename);
						if (leafIndex != std::string::npos)
							leaf = filename.substr(leafIndex + 1);
						if (requiredFilenames.count(leaf) > 0) continue;
						EraseFile(filename.c_str());
					}
				}
			}
			return;
		}
	}
}

void C4StartupModsDownloader::ExecuteCheckDownloadProgress()
{
	// Not even progressing yet?
	if (progressDialog == nullptr) return;

	if (progressDialog->IsAborted())
	{
		CancelRequest();
		return;
	}

	// Let mods check their progress.
	size_t downloadedBytes{ 0 }, totalBytes{ 0 };

	bool anyNotFinished = false;

	for (auto & mod : items)
	{
		mod->CheckProgress();
		size_t downloaded, total;
		std::tie(downloaded, total) = mod->GetProgress();
		
		downloadedBytes += downloaded;
		totalBytes += total;

		if (mod->IsBusy() || (!mod->HasError() && mod->HasFilesRemaining()))
		{
			anyNotFinished = true;
		}
	}

	if (totalBytes)
		progressDialog->SetProgress(100 * downloadedBytes / totalBytes);

	// All done?
	if (!anyNotFinished)
	{
		// Report errors (all in one).
		std::string errorMessage;
		for (auto & mod : items)
		{
			if (mod->WasSuccessful())
			{
				parent->modsDiscovery.AddMod(mod->modID, mod->GetPath(), mod->name);
				parent->QueueSyncWithDiscovery();
			}
			const std::string modError = mod->GetErrorMessage();
			if (!modError.empty())
				errorMessage += "|" + modError;
		}

		CancelRequest();

		if (!errorMessage.empty())
		{
			C4Application::Instance().pGUI->ShowMessageModal(errorMessage.c_str(), LoadResStr("IDS_MODS_NOINSTALL"), C4GUI::MessageDialog::btnOK, C4GUI::Ico_Error);
		}
		return;
	}
}

void C4StartupModsDownloader::ExecuteMetadataUpdate()
{
	if (!progressDialog) return;

	if (progressDialog->IsAborted())
	{
		CancelRequest();
		return;
	}

	// Start querying new metadata?
	if (!postMetadataClient)
	{
		// Find first mod that requires an update.
		for (size_t i = static_cast<size_t>(metadataQueriedForModIdx + 1); i < items.size(); ++i)
		{
			auto &mod = items[i];
			if (!mod->RequiresMetadataUpdate() || mod->HasError()) continue;
			
			std::string progressMessage = FormatString(LoadResStr("IDS_MODS_INSTALL_UPDATEMETADATA_FOR"), mod->name.c_str());
			progressDialog->SetMessage(progressMessage.c_str());

			postMetadataClient = std::make_unique<C4HTTPClient>();

			if (!postMetadataClient->Init() || !postMetadataClient->SetServer((C4StartupModsDlg::GetBaseServerURL() + "uploads/" + mod->modID).c_str()))
			{
				mod->SetError(LoadResStr("IDS_MODS_NOINSTALL_UPDATEMETADATAFAILED"));
				postMetadataClient.reset();
				continue;
			}
			postMetadataClient->SetExpectedResponseType(C4HTTPClient::ResponseType::XML);
			// Do the actual request.
			C4Application::Instance().InteractiveThread.AddProc(postMetadataClient.get());
			postMetadataClient->Query(nullptr, false); // Empty query.
			
			metadataQueriedForModIdx = i;
			return;
		}
		// Nothing to be updated found? Great, give execution back.
		progressDialog->SetProgress(100);
		progressCallback = std::bind(&C4StartupModsDownloader::ExecutePreRequestChecks, this);
		return;
	}

	// We are already running a query!
	assert(metadataQueriedForModIdx >= 0);
	assert(metadataQueriedForModIdx < items.size());
	auto &mod = items[metadataQueriedForModIdx];
	// Check whether the data has arrived yet.
	if (!postMetadataClient->isBusy())
	{
		if (!postMetadataClient->isSuccess())
		{
			Log(postMetadataClient->GetError());
			// Destroy client and try next mod.
			C4Application::Instance().InteractiveThread.RemoveProc(postMetadataClient.get());
			postMetadataClient.reset();

			mod->SetError(LoadResStr("IDS_MODS_NOINSTALL_UPDATEMETADATAFAILED"));
			return;
		}

		tinyxml2::XMLDocument xmlDocument(true, WhitespaceMode);
		xmlDocument.Parse(postMetadataClient->getResultString());
		std::cout << postMetadataClient->getResultString();

		if (xmlDocument.Error() || xmlDocument.RootElement() == nullptr)
		{
			Log(xmlDocument.ErrorStr());
			CancelRequest();
			C4Application::Instance().pGUI->ShowMessageModal(LoadResStr("IDS_MODS_NOINSTALL_UPDATEMETADATAFAILED"), LoadResStr("IDS_MODS_NOINSTALL"), C4GUI::MessageDialog::btnOK, C4GUI::Ico_Resource);
			return;
		}
		const XMLElement *root = xmlDocument.RootElement();
		assert(strcmp(root->Name(), "root") == 0);

		// Re-use the parsing from the list entries.
		ModXMLData modXMLData(root, ModXMLData::Source::DetailView);

		// Empty reply? Skip.
		if (modXMLData.id.empty())
		{
			mod->SetError(LoadResStr("IDS_MODS_NOINSTALL_UPDATEMETADATAFAILED"));
			// Destroy client and try next mod.
			C4Application::Instance().InteractiveThread.RemoveProc(postMetadataClient.get());
			postMetadataClient.reset();
			return;
		}

		// Find the mod matching the id from the metadata.
		size_t foundIdx = 0;
		for (;foundIdx < items.size(); ++foundIdx)
		{
			auto &mod = items[foundIdx];
			if (mod->modID != modXMLData.id) continue;
			mod->FromXMLData(modXMLData);
			break;
		}

		progressDialog->SetProgress(100 * foundIdx / items.size());

		// Somehow, the matching mod could not be found. That should not happen.
		if (foundIdx == items.size())
		{
			Log((std::string("Answer for ") + modXMLData.id + " was not requested.").c_str());
			CancelRequest();
			C4Application::Instance().pGUI->ShowMessageModal(LoadResStr("IDS_MODS_NOINSTALL_UPDATEMETADATAFAILED"), LoadResStr("IDS_MODS_NOINSTALL"), C4GUI::MessageDialog::btnOK, C4GUI::Ico_Resource);
			assert(false);
			return;
		}
		else
		{
			// The mod might have some additional dependencies that need to be retrieved.
			const std::unique_ptr<C4StartupModsDownloader::ModInfo> &mod = items[foundIdx];
			
			for (const std::string &dependency : mod->dependencies)
				AddModToQueue(dependency, dependency);
		}

		C4Application::Instance().InteractiveThread.RemoveProc(postMetadataClient.get());
		postMetadataClient.reset();
	}
}

void C4StartupModsDownloader::RequestConfirmation()
{
	progressCallback = std::bind(&C4StartupModsDownloader::ExecutePreRequestChecks, this);
}

void C4StartupModsDownloader::ExecutePreRequestChecks()
{
	// Disable callback during execution.
	progressCallback = nullptr;

	// In case some of the mods need an information update, do that first.
	for (auto &mod : items)
	{
		if (!mod->RequiresMetadataUpdate() || mod->HasError()) continue;
		progressCallback = std::bind(&C4StartupModsDownloader::ExecuteMetadataUpdate, this);
		GetProgressDialog()->SetTitle(LoadResStr("IDS_MODS_INSTALL_UPDATEMETADATA"));
		return;
	}
	// To be able to check against the installed mods, the discovery needs to be finished.
	parent->modsDiscovery.WaitForDiscoveryFinished();

	// Check all local files for compatibility.
	bool anyModNeedsCheck = false;
	for (auto &mod : items)
	{
		if (!mod->localDiscoveryCheck.needsCheck) continue;

		const bool modInstalled = mod->localDiscoveryCheck.installed = parent->modsDiscovery.IsModInstalled(mod->modID);
		mod->localDiscoveryCheck.basePath = modInstalled ? parent->modsDiscovery.GetModInformation(mod->modID).path : "";
		mod->localDiscoveryCheck.needsCheck = false;

		if (modInstalled)
		{

			for (auto file : mod->files)
			{
				if (file.sha1.empty()) continue;
				mod->localDiscoveryCheck.needsCheck = anyModNeedsCheck = true;
				break;
			}

			if (mod->localDiscoveryCheck.needsCheck)
			{
				mod->localDiscoveryCheck.Start();
			}
		}
	}

	if (anyModNeedsCheck)
	{
		progressCallback = std::bind(&C4StartupModsDownloader::ExecuteWaitForChecksums, this);
		GetProgressDialog()->SetTitle(LoadResStr("IDS_MODS_INSTALL_CHECKFILES"));
		GetProgressDialog()->SetMessage("");
		GetProgressDialog()->SetProgress(0);
	}
	else
	{
		// Just enter it directly.
		ExecuteRequestConfirmation();
	}
}

void C4StartupModsDownloader::ExecuteWaitForChecksums()
{
	for (auto &mod : items)
	{
		if (mod->localDiscoveryCheck.needsCheck)
			return;
	}
	progressCallback = std::bind(&C4StartupModsDownloader::ExecuteRequestConfirmation, this);
}

void C4StartupModsDownloader::ExecuteRequestConfirmation()
{
	progressCallback = nullptr;

	// Calculate total filesize to be downloaded.
	size_t totalSize{ 0 };
	bool atLeastOneFileExisted = false;
	std::string allMissingModNames;
	std::string errorMessages;

	for (auto &mod : items)
	{
		if (mod->localDiscoveryCheck.atLeastOneFileExisted)
			atLeastOneFileExisted = true;
		// All files of an installed mod are up to date: store the new metadata anyway, so that
		// the mod is no longer shown as outdated when only the description changed on the server.
		if (mod->files.empty() && !mod->HasError() && mod->localDiscoveryCheck.installed && mod->localDiscoveryCheck.atLeastOneFileExisted)
		{
			if (mod->StoreMetadata(mod->localDiscoveryCheck.basePath))
			{
				parent->modsDiscovery.RefreshUpdatedAt(mod->modID);
				parent->QueueSyncWithDiscovery();
			}
		}
		if (!mod->files.empty())
		{
			allMissingModNames += (allMissingModNames.empty() ? "\"" : ", \"") + mod->name + "\"";
			for (auto file : mod->files)
			{
				totalSize += file.size;
			}
		}
		if (mod->HasError())
			errorMessages += mod->GetErrorMessage() + "\n";
	}

	// Hide progress bar, so it's not behind the modal dialogs.
	if (progressDialog)
		progressDialog->SetVisibility(false);

	if (totalSize == 0)
	{
		CancelRequest();
		auto icon = C4GUI::Ico_Resource;
		if (!errorMessages.empty())
			errorMessages += "\n";
		if (atLeastOneFileExisted)
		{
			errorMessages += LoadResStr("IDS_MODS_NOINSTALL_ALREADYINSTALLED");
		}
		else
		{
			errorMessages += LoadResStr("IDS_MODS_NOINSTALL_NODATA");
			icon = C4GUI::Ico_Error;
		}
		C4Application::Instance().pGUI->ShowMessageModal(errorMessages.c_str(), LoadResStr("IDS_MODS_NOINSTALL"), C4GUI::MessageDialog::btnOK, icon);
		return;
	}

	std::string filesizeString;
	const size_t totalSizeMB = (totalSize / 1000 + 500) / 1000;
	if (totalSizeMB == 0)
	{
		filesizeString = "< 1 MB";
	}
	else
	{
		filesizeString = std::string("~ ") + std::to_string(totalSizeMB) + " MB";
	}

	std::string confirmationMessage = FormatString(LoadResStr("IDS_MODS_INSTALL_CONFIRM"), allMissingModNames.c_str(), filesizeString.c_str());
	auto *callbackHandler = new C4GUI::CallbackHandler<C4StartupModsDownloader>(this, &C4StartupModsDownloader::OnConfirmInstallation);
	auto *dialog = new C4GUI::ConfirmationDialog(confirmationMessage.c_str(), LoadResStr("IDS_MODS_INSTALL_CONFIRM_TITLE"), callbackHandler, C4GUI::MessageDialog::btnYesNo, false, C4GUI::Icons::Ico_Save);
	parent->GetScreen()->ShowRemoveDlg(dialog);
}

void C4StartupModsDownloader::ModInfo::LocalDiscoveryCheck::Execute()
{
	assert(installed);

	for (auto fileIterator = mod.files.begin(); fileIterator != mod.files.end();)
	{
		auto &file = *fileIterator;
		bool fileExists = false;

		// Check if the file already exists.
		if (!file.sha1.empty())
		{
			const std::string &hashString = file.sha1;
			uint8_t hash[SHA_DIGEST_LENGTH];
			const std::string filePath = basePath + DirectorySeparator + file.name;
			if (GetFileSHA1(filePath.c_str(), hash))
			{
				fileExists = true;

				// Match hashes (string against byte array).
				const size_t byteLen = 2;
				size_t index = 0;
				for (size_t offset = 0; offset < hashString.size(); offset += byteLen, index += 1)
				{
					// Oddly, the indices of the byte array do not correspond 1-to-1 to a standard sha1 string.
					const size_t hashIndex = (index / 4 * 4) + (3 - (index % 4));
					const uint8_t &byte = hash[hashIndex];

					const std::string byteStr = hashString.substr(offset, byteLen);
					unsigned char byteStrValue = static_cast<unsigned char> (std::stoi(byteStr, nullptr, 16));

					if (byteStrValue != byte)
					{
						fileExists = false;
						break;
					}
				}
			}
		}

		if (fileExists)
		{
			fileIterator = mod.files.erase(fileIterator);
			atLeastOneFileExisted = true;
		}
		else
		{
			++fileIterator;
		}
	}

	// Fire-once check done.
	needsCheck = false;
	StdThread::SignalStop();
}


// ----------- C4StartupModsDlg ---------------------------------------------------------------------------------

// dark translucent panel with a light outline; the top line can leave a gap for the active tab
class C4StartupModsDlg::Panel : public C4GUI::Window
{
	int32_t iGapX{0}, iGapWdt{0};
public:
	Panel(const C4Rect &rc) { SetBounds(rc); }
	void SetTopGap(int32_t x, int32_t wdt) { iGapX = x; iGapWdt = wdt; }
protected:
	void DrawElement(C4TargetFacet &cgo) override
	{
		const float x0 = cgo.TargetX + rcBounds.x, y0 = cgo.TargetY + rcBounds.y;
		const float w = rcBounds.Wdt, h = rcBounds.Hgt;
		const uint32_t line = C4GUI_FormPanelRuleClr;
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, w, h, ModsPanelBGClr, ModsPanelBGClr, ModsPanelBGClr, ModsPanelBGClr, nullptr);
		if (iGapWdt > 0)
		{
			C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, iGapX + 1, 1, line, line, line, line, nullptr);
			const float gap_end = iGapX + iGapWdt - 1;
			C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0 + gap_end, y0, w - gap_end, 1, line, line, line, line, nullptr);
		}
		else
			C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, w, 1, line, line, line, line, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0 + h - 1, w, 1, line, line, line, line, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0 + 1, 1, h - 2, line, line, line, line, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0 + w - 1, y0 + 1, 1, h - 2, line, line, line, line, nullptr);
	}
};

// text of the details; the scroll bar is only shown for long texts
class C4StartupModsDlg::DetailText : public C4GUI::TextWindow
{
public:
	DetailText(C4Rect &rc) : C4GUI::TextWindow(rc, 0, 0, 0, 100, 8192, "", false, nullptr, 0, false)
	{
		// hides the bar when the text fits; its space stays reserved, because the text is not wrapped again
		SetDecoration(false, false, nullptr, true);
		UpdateSize();
	}
protected:
	void UpdateSize() override
	{
		C4GUI::TextWindow::UpdateSize();
		// keep the text away from the scroll bar
		C4Rect rc = pLogBuffer->GetBounds();
		rc.Wdt = std::max<int32_t>(10, pClientWindow->GetClientRect().Wdt - 12);
		pLogBuffer->SetBounds(rc);
	}
};

// tab above a panel; the active tab has the panel's background and joins it
class C4StartupModsDlg::TabButton : public C4GUI::Button
{
	bool fActive{false};
public:
	TabButton(const char *szText, const C4Rect &rc) : C4GUI::Button(szText, rc) {}
	void SetActive(bool fToVal) { fActive = fToVal; }
protected:
	void DrawElement(C4TargetFacet &cgo) override
	{
		CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
		const float x0 = cgo.TargetX + rcBounds.x, y0 = cgo.TargetY + rcBounds.y;
		const float w = rcBounds.Wdt, h = rcBounds.Hgt;
		const uint32_t bg = fActive ? ModsPanelBGClr : ModsTabBGClr, line = C4GUI_FormPanelRuleClr;
		const bool fHighlight = !fActive && fMouseOver && IsInActiveDlg(false);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, w, h, bg, bg, bg, bg, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0, w, 1, line, line, line, line, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0, y0 + 1, 1, h - 1, line, line, line, line, nullptr);
		C4Application::Instance().pDraw->DrawBoxFade(cgo.Surface, x0 + w - 1, y0 + 1, 1, h - 1, line, line, line, line, nullptr);
		const uint32_t clr = fActive ? C4GUI_ButtonFontClr : (fHighlight ? 0xffffffff : C4GUI_FormPanelLabelClr);
		C4Application::Instance().pDraw->TextOut(sText.c_str(), font, 1.0f, cgo.Surface, x0 + w / 2, y0 + (h - font.GetFontHeight()) / 2, clr, ACenter, false);
	}
};

// small button drawn as a form field, for the dark panels
class C4StartupModsDlg::FormButton : public C4GUI::Button
{
public:
	FormButton(const char *szText, const C4Rect &rc) : C4GUI::Button(szText, rc) {}
	static int32_t GetWidth(const char *szText)
	{
		int32_t w = 0, h = 0;
		C4Application::Instance().GraphicsResource.TextFont.GetTextExtent(szText, w, h, false);
		return w + 2 * 16;
	}
protected:
	void DrawElement(C4TargetFacet &cgo) override
	{
		CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
		const float x0 = cgo.TargetX + rcBounds.x, y0 = cgo.TargetY + rcBounds.y;
		const bool fHighlight = fEnabled && (HasDrawFocus() || (fMouseOver && IsInActiveDlg(false)));
		const C4GUI::FormColors &colors = C4GUI::GetFormColors(C4GUI::FormVariant::Panel);
		C4GUI::DrawFormField(cgo.Surface, x0, y0, rcBounds.Wdt, rcBounds.Hgt, colors, fHighlight, fDown);
		const int32_t iTxtOff = fDown ? 1 : 0;
		C4Application::Instance().pDraw->TextOut(sText.c_str(), font, 1.0f, cgo.Surface, x0 + rcBounds.Wdt / 2.0f + iTxtOff, y0 + (rcBounds.Hgt - font.GetFontHeight()) / 2 + iTxtOff, fEnabled ? colors.button_text : 0x80ffd23f, ACenter, false);
	}
};

C4StartupModsDlg::C4StartupModsDlg() : C4StartupDlg(LoadResStr("IDS_DLG_MODS")), modsDiscovery(this)
{
	// ctor
	// key bindings
	C4CustomKey::CodeList keys;
	keys.push_back(C4KeyCodeEx(K_BACK)); keys.push_back(C4KeyCodeEx(K_LEFT));
	pKeyBack = std::make_unique<C4KeyBinding>(keys, "StartupNetBack", KEYSCOPE_Gui,
	                            new C4GUI::DlgKeyCB<C4StartupModsDlg>(*this, &C4StartupModsDlg::KeyBack), C4CustomKey::PRIO_Dlg);
	pKeyRefresh = std::make_unique<C4KeyBinding>(C4KeyCodeEx(K_F5), "StartupNetReload", KEYSCOPE_Gui,
	                               new C4GUI::DlgKeyCB<C4StartupModsDlg>(*this, &C4StartupModsDlg::KeyRefresh), C4CustomKey::PRIO_CtrlOverride);

	CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
	const int32_t iLineHgt = font.GetLineHeight();

	// screen calculations
	UpdateSize();
	C4GUI::ComponentAligner caMain(GetClientRect(), 0,0, true);
	const C4Rect rcButtonArea = caMain.GetFromBottom(caMain.GetHeight()/7);
	const int32_t iMarginX = std::max<int32_t>(C4GUI_DefDlgIndent, caMain.GetWidth()/20);
	C4Rect rcContent = caMain.GetAll();
	rcContent.x += iMarginX; rcContent.Wdt -= 2 * iMarginX;
	const int32_t iPanelGap = 16, iPad = 12;

	// tabs
	const int32_t iTabHgt = iLineHgt + 12;
	int32_t iTabWdt = 0, iTabInstalledWdt = 0, h = 0;
	const char *szTabOnline = LoadResStr("IDS_MODS_TAB_ONLINE");
	font.GetTextExtent(szTabOnline, iTabWdt, h, false);
	font.GetTextExtent(FormatString(LoadResStr("IDS_MODS_TAB_INSTALLED"), 999).c_str(), iTabInstalledWdt, h, false);
	iTabWdt += 2 * 18; iTabInstalledWdt += 2 * 18;
	C4Rect rcTab(rcContent.x, rcContent.y, iTabWdt, iTabHgt);
	pTabOnline = new C4GUI::CallbackButton<C4StartupModsDlg, TabButton>(szTabOnline, rcTab, &C4StartupModsDlg::OnTabOnline);
	pTabOnline->SetToolTip(LoadResStr("IDS_MODS_TAB_ONLINE_DESC"));
	rcTab.x += iTabWdt + 4; rcTab.Wdt = iTabInstalledWdt;
	pTabInstalled = new C4GUI::CallbackButton<C4StartupModsDlg, TabButton>(FormatString(LoadResStr("IDS_MODS_TAB_INSTALLED"), 0).c_str(), rcTab, &C4StartupModsDlg::OnTabInstalled);
	pTabInstalled->SetToolTip(LoadResStr("IDS_MODS_SHOWINSTALLED_DESC"));

	// panels: list on the left, details of the selected mod on the right
	const int32_t iPanelTop = rcContent.y + iTabHgt, iPanelHgt = rcContent.y + rcContent.Hgt - iPanelTop;
	const int32_t iListPanelWdt = rcContent.Wdt * 55 / 100;
	C4Rect rcListPanel(rcContent.x, iPanelTop, iListPanelWdt, iPanelHgt);
	C4Rect rcDetailPanel(rcContent.x + iListPanelWdt + iPanelGap, iPanelTop, rcContent.Wdt - iListPanelWdt - iPanelGap, iPanelHgt);
	pListPanel = new Panel(rcListPanel);
	AddElement(pListPanel);
	AddElement(new Panel(rcDetailPanel));
	AddElement(pTabOnline);
	AddElement(pTabInstalled);

	// list panel, first row: search and sorting
	sortingOptions =
	{
		{ "title", "IDS_MODS_SORT_NAME_UP", "IDS_MODS_SORT_NAME_DOWN" },
		{ "updatedAt", "IDS_MODS_SORT_DATE_DOWN", "IDS_MODS_SORT_DATE_UP" },
	};
	int32_t maxSortLabelWidth = 0;
	for (auto &option : sortingOptions)
	{
		for (auto label : { &SortingOption::titleAsc, &SortingOption::titleDesc })
		{
			option.*label = LoadResStr(option.*label);
			int32_t iSortWdt = 0, iSortHgt = 0;
			font.GetTextExtent(option.*label, iSortWdt, iSortHgt, true);
			maxSortLabelWidth = std::max(maxSortLabelWidth, iSortWdt);
		}
	}
	const int32_t iSortWdt = maxSortLabelWidth + 2 * C4GUI_FormFieldPadding + 20;
	const int32_t iInnerX = rcListPanel.x + iPad, iInnerWdt = rcListPanel.Wdt - 2 * iPad;
	int32_t y = rcListPanel.y + iPad;
	const char *szSearchTip = LoadResStr("IDS_MODS_SEARCH_DESC");
	pSearchFieldEdt = new C4GUI::CallbackEdit<C4StartupModsDlg>(C4Rect(0,0,10,10), this, &C4StartupModsDlg::OnSearchFieldEnter);
	C4GUI::AddFormFieldRow(this, C4Rect(iInnerX, y, iInnerWdt - iSortWdt - C4GUI_FormLabelSpacing, C4GUI_FormFieldHgt), LoadResStr("IDS_NET_MSSEARCH"), szSearchTip, pSearchFieldEdt, C4GUI::FormVariant::Panel);
	pSortComboBox = new C4GUI::ComboBox(C4Rect(iInnerX + iInnerWdt - iSortWdt, y, iSortWdt, C4GUI_FormFieldHgt));
	pSortComboBox->SetFont(&font);
	pSortComboBox->SetFormStyle(C4GUI::FormVariant::Panel);
	pSortComboBox->SetComboCB(new C4GUI::ComboBox_FillCallback<C4StartupModsDlg>(this, &C4StartupModsDlg::OnSortComboFill, &C4StartupModsDlg::OnSortComboSelChange));
	pSortComboBox->SetText(LoadResStr("IDS_MODS_SORT"));
	AddElement(pSortComboBox);
	y += C4GUI_FormFieldHgt + C4GUI_FormRowSpacing;
	const int32_t iFilterRowY = y;

	// second row: filters and the search button (online tab only)
	{
		int32_t x = iInnerX;
		auto addCheckbox = [&](C4GUI::CheckBox **checkbox, const char *szText, const char *szTooltip)
		{
			int32_t w = 0, h = 0;
			font.GetTextExtent(szText, w, h, true);
			w += C4GUI_FormCheckSize + C4GUI_FormFieldPadding + 4;
			*checkbox = new C4GUI::CheckBox(C4Rect(x, y, w, C4GUI_FormFieldHgt), szText, true);
			(*checkbox)->SetFont(&font, C4GUI_FormPanelLabelClr, 0x80ffebc8);
			(*checkbox)->SetFormStyle(C4GUI::FormVariant::Panel);
			(*checkbox)->SetToolTip(szTooltip);
			AddElement(*checkbox);
			x += w + 18;
		};
		addCheckbox(&filters.showCompatible, LoadResStr("IDS_MODS_FILTER_COMPATIBLE"), LoadResStr("IDS_MODS_FILTER_COMPATIBLE_DESC"));
		addCheckbox(&filters.showPlayable, LoadResStr("IDS_MODS_FILTER_PLAYABLE"), LoadResStr("IDS_MODS_FILTER_PLAYABLE_DESC"));
		const char *szSearchOnline = LoadResStr("IDS_MODS_SEARCH_ONLINE");
		const int32_t iBtnWdt = FormButton::GetWidth(szSearchOnline);
		C4Rect rcBtn(iInnerX + iInnerWdt - iBtnWdt, y, iBtnWdt, C4GUI_FormFieldHgt);
		btnSearchOnline = new C4GUI::CallbackButton<C4StartupModsDlg, FormButton>(szSearchOnline, rcBtn, &C4StartupModsDlg::OnSearchOnlineBtn);
		btnSearchOnline->SetToolTip(LoadResStr("IDS_MODS_SEARCH_ONLINE_DESC"));
		AddElement(btnSearchOnline);
	}
	y += C4GUI_FormFieldHgt + C4GUI_FormRowSpacing;

	// the list, below a line; on the installed tab it moves up into the place of the filter row
	const int32_t iListBottom = rcListPanel.y + rcListPanel.Hgt - 4;
	rcListOnline.Set(rcListPanel.x + 4, y, rcListPanel.Wdt - 8, iListBottom - y);
	rcListInstalled.Set(rcListPanel.x + 4, iFilterRowY, rcListPanel.Wdt - 8, iListBottom - iFilterRowY);
	pListRule = new C4GUI::HorizontalLine(rcListOnline, C4GUI_FormPanelRuleClr, 0);
	pListRule->SetBounds(C4Rect(iInnerX, y - 1, iInnerWdt, 1));
	AddElement(pListRule);
	pGameSelList = new C4GUI::ListBox(rcListOnline);
	pGameSelList->SetDecoration(false, nullptr, true, false);
	pGameSelList->UpdateElementPositions();
	pGameSelList->SetSelectionDblClickFn(new C4GUI::CallbackHandler<C4StartupModsDlg>(this, &C4StartupModsDlg::OnSelDblClick));
	pGameSelList->SetSelectionChangeCallbackFn(new C4GUI::CallbackHandler<C4StartupModsDlg>(this, &C4StartupModsDlg::OnSelChange));
	AddElement(pGameSelList);

	// details panel: icon, title and author at the top, the description below, buttons at the bottom
	{
		const int32_t iDetailPad = 16;
		C4GUI::ComponentAligner caDetail(rcDetailPanel, iDetailPad, iDetailPad);
		CStdFont &titleFont = C4Application::Instance().GraphicsResource.CaptionFont;
		const int32_t iTitleHgt = titleFont.GetLineHeight();
		const int32_t iHeaderHgt = std::max<int32_t>(iTitleHgt + iLineHgt, C4GUI_IconExWdt * 3 / 4);
		C4Rect rcHeader = caDetail.GetFromTop(iHeaderHgt);
		const int32_t iIconSize = iHeaderHgt;
		details.icon = new C4GUI::Icon(C4Rect(rcHeader.x, rcHeader.y, iIconSize, iIconSize), C4GUI::Ico_None);
		AddElement(details.icon);
		const int32_t iTextX = rcHeader.x + iIconSize + 12;
		const int32_t iTextY = rcHeader.y + (iHeaderHgt - iTitleHgt - iLineHgt) / 2;
		details.title = new C4GUI::Label("", C4Rect(iTextX, iTextY, rcHeader.x + rcHeader.Wdt - iTextX, iTitleHgt), ALeft, 0xffffffff, &titleFont, false, false, false);
		AddElement(details.title);
		details.author = new C4GUI::Label("", C4Rect(iTextX, iTextY + iTitleHgt, rcHeader.x + rcHeader.Wdt - iTextX, iLineHgt), ALeft, ModsMutedClr, &font, false, false, false);
		AddElement(details.author);
		details.rcButtons = caDetail.GetFromBottom(C4GUI_FormFieldHgt + 4);
		// hint on the installed tab, above the buttons
		const char *szHint = LoadResStr("IDS_MODS_SHOWINSTALLED_HINT");
		const auto [sHintBroken, iHintHgt] = font.BreakMessage(szHint, caDetail.GetWidth(), true);
		C4Rect rcHint = caDetail.GetFromBottom(iHintHgt + C4GUI_FormRowSpacing);
		rcHint.Hgt -= C4GUI_FormRowSpacing;
		details.hint = new C4GUI::Label(sHintBroken.c_str(), rcHint, ALeft, ModsMutedClr, &font, false, false, true);
		AddElement(details.hint);
		C4Rect rcText = caDetail.GetAll();
		// the text window has its own margins
		rcText.x -= 10; rcText.Wdt += 10;
		rcText.y -= 4; rcText.Hgt += 4;
		// without the hint (online tab), the text goes down to the buttons
		details.rcTextInstalled = rcText;
		details.rcTextOnline = rcText;
		details.rcTextOnline.Hgt = rcHint.y + rcHint.Hgt - rcText.y;
		details.text = new DetailText(rcText);
		AddElement(details.text);
		// rows of facts and tags below the text; placed when a mod is selected
		for (size_t i = 0; i < details.rowIcons.size(); ++i)
		{
			details.rowIcons[i] = new C4GUI::Icon(C4Rect(0, 0, iLineHgt, iLineHgt), C4GUI::Ico_None);
			AddElement(details.rowIcons[i]);
			details.rowLabels[i] = new C4GUI::Label("", C4Rect(0, 0, 10, iLineHgt), ALeft, C4GUI_FormPanelLabelClr, &font, false, false, true);
			AddElement(details.rowLabels[i]);
		}
	}
	AddElement(btnInstall = new C4GUI::CallbackButton<C4StartupModsDlg, FormButton>(LoadResStr("IDS_MODS_INSTALL"), details.rcButtons, &C4StartupModsDlg::OnInstallModBtn));
	btnInstall->SetToolTip(LoadResStr("IDS_MODS_INSTALL_DESC"));
	AddElement(btnRemove = new C4GUI::CallbackButton<C4StartupModsDlg, FormButton>(LoadResStr("IDS_MODS_UNINSTALL"), details.rcButtons, &C4StartupModsDlg::OnUninstallModBtn));
	btnRemove->SetToolTip(LoadResStr("IDS_MODS_UNINSTALL_DESC"));

	// buttons below the panels, aligned to their outer edges
	{
		int32_t iButtonWidth, iCaptionFontHgt;
		C4Application::Instance().GraphicsResource.CaptionFont.GetTextExtent("<< BACK", iButtonWidth, iCaptionFontHgt, true);
		iButtonWidth = std::min<int32_t>(iButtonWidth * 3, rcContent.Wdt / 4);
		const int32_t iButtonY = rcButtonArea.y + (rcButtonArea.Hgt - C4GUI_ButtonHgt) / 2;
		C4Rect rcBack(rcContent.x, iButtonY, iButtonWidth, C4GUI_ButtonHgt);
		C4Rect rcUpdateAll(rcContent.x + rcContent.Wdt - iButtonWidth, iButtonY, iButtonWidth, C4GUI_ButtonHgt);
		C4GUI::CallbackButton<C4StartupModsDlg> *btn;
		AddElement(btn = new C4GUI::CallbackButton<C4StartupModsDlg>(LoadResStr("IDS_BTN_BACK"), rcBack, &C4StartupModsDlg::OnBackBtn));
		btn->SetToolTip(LoadResStr("IDS_DLGTIP_BACKMAIN"));
		AddElement(btn = new C4GUI::CallbackButton<C4StartupModsDlg>(LoadResStr("IDS_MODS_UPDATEALL"), rcUpdateAll, &C4StartupModsDlg::OnUpdateAllBtn));
		btn->SetToolTip(LoadResStr("IDS_MODS_UPDATEALL_DESC"));
	}

	SetTabState(false);
	UpdateDetails();

	// initial focus
	SetFocus(GetDlgModeFocusControl(), false);
	
	// register timer
	C4Application::Instance().Add(this);

	// register as receiver of reference notifies
	C4Application::Instance().InteractiveThread.SetCallback(Ev_HTTP_Response, this);
}

void C4StartupModsDlg::SetTabState(bool installed)
{
	showingInstalled = installed;
	pTabOnline->SetActive(!installed);
	pTabInstalled->SetActive(installed);
	const C4Rect &rcActive = (installed ? pTabInstalled : pTabOnline)->GetBounds();
	pListPanel->SetTopGap(rcActive.x - pListPanel->GetBounds().x, rcActive.Wdt);
	filters.showCompatible->SetVisibility(!installed);
	filters.showPlayable->SetVisibility(!installed);
	btnSearchOnline->SetVisibility(!installed);
	const C4Rect &rcList = installed ? rcListInstalled : rcListOnline;
	C4Rect rcRule = pListRule->GetBounds();
	rcRule.y = rcList.y - 1;
	pListRule->SetBounds(rcRule);
	pGameSelList->SetBounds(rcList);
	details.hint->SetVisibility(installed);
	UpdateDetails();
}

void C4StartupModsDlg::SetTab(bool installed)
{
	if (installed)
		UpdateList(false, true);
	else
		QueryModList();
}

void C4StartupModsDlg::ReloadCurrentTab()
{
	SetTab(showingInstalled);
}

void C4StartupModsDlg::UpdateInstalledTabText()
{
	size_t count = 0;
	if (modsDiscovery.IsDiscoveryFinished())
	{
		auto lock = modsDiscovery.Lock();
		count = modsDiscovery.GetAllModInformation().size();
	}
	pTabInstalled->SetText(FormatString(LoadResStr("IDS_MODS_TAB_INSTALLED"), static_cast<int>(count)).c_str());
}

void C4StartupModsDlg::UpdateDetails()
{
	C4StartupModsListEntry *selected = static_cast<C4StartupModsListEntry*>(pGameSelList->GetSelectedItem());
	if (selected && selected->IsInfoEntry()) selected = nullptr;

	CStdFont &font = C4Application::Instance().GraphicsResource.TextFont;
	const int32_t iLineHgt = font.GetLineHeight();

	// Rows below the description: facts first, then the tags with their icons (the same icons as in the list).
	struct Row { C4GUI::Icons icon; std::string text; const char *tooltip; bool gapBefore; };
	std::vector<Row> rows;
	if (selected)
	{
		const ModXMLData &data = selected->GetModXMLData();
		auto addFact = [&](const char *szKey, const std::string &value)
		{
			if (value.empty()) return;
			rows.push_back({ C4GUI::Ico_None, ColorText(std::string(LoadResStr(szKey)) + ":", ModsMutedClr) + " " + ColorText(value, 0xffffffff), nullptr, false });
		};
		std::string status;
		switch (selected->GetState())
		{
		case C4StartupModsListEntry::State::NotInstalled: status = LoadResStr("IDS_MODS_NOTINSTALLED"); break;
		case C4StartupModsListEntry::State::Installed: status = ColorText(LoadResStr("IDS_MODS_INSTALLED"), ModsInstalledClr); break;
		case C4StartupModsListEntry::State::UpdateAvailable: status = ColorText(LoadResStr("IDS_MODS_UPDATEAVAILABLE"), ModsUpdateClr); break;
		}
		addFact("IDS_MODS_DETAIL_STATUS", status);
		// newest upload; and the installed one if it is older
		const std::string online = GetOnlineUpdatedAt(data.id);
		addFact("IDS_MODS_DETAIL_UPDATED", GetDate(online.empty() ? data.updatedAt : online));
		if (selected->GetState() == C4StartupModsListEntry::State::UpdateAvailable && modsDiscovery.IsDiscoveryFinished() && modsDiscovery.IsModInstalled(data.id))
			addFact("IDS_MODS_DETAIL_INSTALLEDVERSION", GetDate(modsDiscovery.GetModInformation(data.id).updatedAt));
		size_t size = 0;
		for (auto &file : data.files) size += file.size;
		if (size > 0)
			addFact("IDS_MODS_DETAIL_SIZE", size >= 1000000 ? FormatString("%.1f MB", size / 1000000.0).c_str() : FormatString("%d KB", static_cast<int>((size + 999) / 1000)).c_str());

		const size_t firstTag = rows.size();
		if (selected->HasTag(".scenario"))
			rows.push_back({ C4GUI::Ico_Gfx, LoadResStr("IDS_MODS_TAG_SCENARIO"), LoadResStr("IDS_MODS_TAGS_SCENARIO"), false });
		if (selected->HasTag(".objects"))
			rows.push_back({ C4GUI::Ico_Definition, LoadResStr("IDS_MODS_TAG_OBJECTS"), LoadResStr("IDS_MODS_TAGS_OBJECT"), false });
		if (selected->HasTag("multiplayer"))
			rows.push_back({ C4GUI::Ico_Team, LoadResStr("IDS_MODS_TAG_MULTIPLAYER"), LoadResStr("IDS_MODS_TAGS_MULTIPLAYER"), false });
		if (!data.metadataMissing)
		{
			if (selected->IsIncompatible())
				rows.push_back({ C4GUI::Ico_Error, FormatString(LoadResStr("IDS_MODS_TAG_INCOMPATIBLE"), static_cast<int>(C4XVER1)).c_str(), nullptr, false });
			else
				rows.push_back({ C4GUI::Ico_Clonk, FormatString(LoadResStr("IDS_MODS_TAG_COMPATIBLE"), static_cast<int>(C4XVER1)).c_str(), LoadResStr("IDS_MODS_TAGS_COMPATIBLE"), false });
		}
		const std::string other = selected->GetOtherTagsText();
		if (!other.empty())
		{
			const std::string key = std::string(LoadResStr("IDS_MODS_DETAIL_TAGS")) + ": ";
			int32_t key_wdt = 0, h = 0;
			font.GetTextExtent(key.c_str(), key_wdt, h, false);
			const int32_t avail = details.rcTextOnline.Wdt - 10 - key_wdt - 8;
			rows.push_back({ C4GUI::Ico_None, ColorText(key, ModsMutedClr) + FitText(font, other, avail), nullptr, false });
		}
		if (firstTag > 0 && firstTag < rows.size())
			rows[firstTag].gapBefore = true;
	}
	if (rows.size() > details.rowIcons.size()) rows.resize(details.rowIcons.size());

	// the rows sit at the bottom of the text area; the description gets the rest
	const int32_t iRowHgt = iLineHgt + 4, iGap = 8;
	int32_t iRowsHgt = 0;
	for (auto &row : rows) iRowsHgt += iRowHgt + (row.gapBefore ? iGap : 0);
	C4Rect rcText = showingInstalled ? details.rcTextInstalled : details.rcTextOnline;
	const int32_t iRowsBottom = rcText.y + rcText.Hgt;
	if (iRowsHgt) rcText.Hgt = std::max<int32_t>(iLineHgt * 2, rcText.Hgt - iRowsHgt - 12);
	details.text->SetBounds(rcText);
	const int32_t iRowX = rcText.x + 10, iRowWdt = rcText.Wdt - 10;
	int32_t y = iRowsBottom - iRowsHgt;
	for (size_t i = 0; i < details.rowIcons.size(); ++i)
	{
		C4GUI::Icon *icon = details.rowIcons[i];
		C4GUI::Label *label = details.rowLabels[i];
		if (i >= rows.size())
		{
			icon->SetVisibility(false);
			label->SetVisibility(false);
			continue;
		}
		const Row &row = rows[i];
		if (row.gapBefore) y += iGap;
		int32_t text_x = iRowX;
		icon->SetVisibility(row.icon != C4GUI::Ico_None);
		if (row.icon != C4GUI::Ico_None)
		{
			icon->SetIcon(row.icon);
			icon->SetBounds(C4Rect(iRowX, y + (iRowHgt - iLineHgt) / 2, iLineHgt, iLineHgt));
			icon->SetToolTip(row.tooltip);
			text_x += iLineHgt + 8;
		}
		label->SetVisibility(true);
		label->SetBounds(C4Rect(text_x, y + (iRowHgt - iLineHgt) / 2, iRowX + iRowWdt - text_x, iLineHgt));
		label->SetText(row.text.c_str(), false);
		label->SetToolTip(row.tooltip);
		y += iRowHgt;
	}

	details.text->ClearText(false);
	btnInstall->SetVisibility(selected != nullptr);
	btnRemove->SetVisibility(selected != nullptr && selected->IsInstalled());
	details.icon->SetVisibility(selected != nullptr);
	if (!selected)
	{
		details.title->SetText("");
		details.author->SetText("");
		details.text->AddTextLine(LoadResStr("IDS_MODS_DETAIL_NOSELECTION"), &font, ModsMutedClr, false, false);
		details.text->UpdateHeight();
		return;
	}

	const ModXMLData &data = selected->GetModXMLData();
	details.icon->SetIcon(selected->GetDefaultIcon());
	details.title->SetText(FitText(C4Application::Instance().GraphicsResource.CaptionFont, data.title.empty() ? "???" : data.title, details.title->GetBounds().Wdt).c_str(), false);
	details.author->SetText(data.author.empty() ? "" : FitText(font, FormatString(LoadResStr("IDS_MODS_BYAUTHOR"), data.author.c_str()).c_str(), details.author->GetBounds().Wdt).c_str(), false);

	// description
	if (data.metadataMissing)
		details.text->AddTextLine(LoadResStr("IDS_MODS_METADATA_MISSING"), &font, C4GUI_FormPanelLabelClr, false, false);
	else
	{
		std::string description = data.longDescription.empty() ? data.description : data.longDescription;
		// descriptions are written in Markdown: show links by their text and drop horizontal rules
		description = std::regex_replace(description, std::regex("\\[([^\\]]*)\\]\\([^)]*\\)"), "$1");
		description = std::regex_replace(description, std::regex("-{4,}\\s*"), "");
		if (!description.empty())
			details.text->AddTextLine(description.c_str(), &font, C4GUI_FormPanelLabelClr, false, false);
	}
	details.text->UpdateHeight();
	details.text->SetScrollPos(0);

	// buttons: install or update; remove when installed
	if (selected->IsInstalled())
	{
		btnInstall->SetText(LoadResStr("IDS_MODS_UPDATE"));
		btnInstall->SetToolTip(LoadResStr("IDS_MODS_UPDATE_DESC"));
	}
	else
	{
		btnInstall->SetText(LoadResStr("IDS_MODS_INSTALL"));
		btnInstall->SetToolTip(LoadResStr("IDS_MODS_INSTALL_DESC"));
	}
	C4Rect rcInstall = details.rcButtons, rcRemove = details.rcButtons;
	if (selected->IsInstalled())
	{
		rcInstall.Wdt = (details.rcButtons.Wdt - 10) / 2;
		rcRemove.x = rcInstall.x + rcInstall.Wdt + 10;
		rcRemove.Wdt = details.rcButtons.Wdt - rcInstall.Wdt - 10;
	}
	btnInstall->SetBounds(rcInstall);
	btnRemove->SetBounds(rcRemove);
}

std::string C4StartupModsDlg::GetOnlineUpdatedAt(const std::string &id) const
{
	auto it = onlineUpdatedAt.find(id);
	return it == onlineUpdatedAt.end() ? "" : it->second;
}

void C4StartupModsDlg::RefreshInstalledStates()
{
	if (!modsDiscovery.IsDiscoveryFinished()) return;
	for (C4GUI::Element *pElem = pGameSelList->GetFirst(); pElem; pElem = pElem->GetNext())
	{
		C4StartupModsListEntry *pEntry = static_cast<C4StartupModsListEntry *>(pElem);
		if (pEntry->IsInfoEntry()) continue;
		if (modsDiscovery.IsModInstalled(pEntry->GetID()))
		{
			C4StartupModsLocalModDiscovery::ModsInfo info = modsDiscovery.GetModInformation(pEntry->GetID());
			pEntry->UpdateInstalledState(&info, GetOnlineUpdatedAt(pEntry->GetID()));
		}
		else
			pEntry->UpdateInstalledState(nullptr, GetOnlineUpdatedAt(pEntry->GetID()));
	}
	UpdateDetails();
}

void C4StartupModsDlg::QueryUpdateCheck(int skip)
{
	updateCheckSkip = skip;
	updateCheckClient = std::make_unique<C4HTTPClient>();
	const std::string url = GetBaseServerURL() + "uploads?limit=100&skip=" + std::to_string(skip);
	if (!updateCheckClient->Init() || !updateCheckClient->SetServer(url.c_str()))
	{
		updateCheckClient.reset();
		return;
	}
	updateCheckClient->SetExpectedResponseType(C4HTTPClient::ResponseType::XML);
	updateCheckClient->SetNotify(&C4Application::Instance().InteractiveThread);
	// start the request before the interactive thread polls the client
	updateCheckClient->Query(nullptr, false);
	C4Application::Instance().InteractiveThread.AddProc(updateCheckClient.get());
}

void C4StartupModsDlg::CheckUpdateCheckResult()
{
	if (!updateCheckClient || updateCheckClient->isBusy()) return;
	C4Application::Instance().InteractiveThread.RemoveProc(updateCheckClient.get());
	std::unique_ptr<C4HTTPClient> client = std::move(updateCheckClient);
	if (!client->isSuccess()) return; // just no update information then
	tinyxml2::XMLDocument xmlDocument(true, WhitespaceMode);
	xmlDocument.Parse(client->getResultString());
	if (xmlDocument.Error() || !xmlDocument.RootElement()) return;
	const XMLElement *root = xmlDocument.RootElement();
	int total = 0, count = 0;
	if (const XMLElement *meta = root->FirstChildElement("meta"))
	{
		try { total = std::stoi(getSafeStringValue(meta, "total", "0")); }
		catch (...) {}
	}
	if (const XMLElement *resources = root->FirstChildElement("resources"))
		for (const XMLElement *e = resources->FirstChildElement("item"); e; e = e->NextSiblingElement("item"))
		{
			++count;
			const std::string id = getSafeStringValue(e, "id", ""), updated = getSafeStringValue(e, "updatedAt", "");
			if (!id.empty() && !updated.empty())
				onlineUpdatedAt[id] = updated;
		}
	// more pages?
	if (count > 0 && updateCheckSkip + count < total)
		QueryUpdateCheck(updateCheckSkip + count);
	RefreshInstalledStates();
}

std::string C4StartupModsDlg::GetBaseServerURL()
{
	std::string base = C4Config::Active().Network.GetModDatabaseServerAddress();
	assert(!base.empty());
	if (base.empty()) return base;
	if (base.back() != '/')
		base += "/";
	return base;
}

std::string C4StartupModsDlg::GetOpenClonkVersionStringTag()
{
	return "openclonk-" + std::to_string(C4XVER1);
}

C4StartupModsDlg::~C4StartupModsDlg()
{
	CancelRequest();
	if (updateCheckClient)
	{
		C4Application::Instance().InteractiveThread.RemoveProc(updateCheckClient.get());
		updateCheckClient.reset();
	}
	// disable notifies
	C4Application::Instance().InteractiveThread.ClearCallback(Ev_HTTP_Response, this);

	C4Application::Instance().Remove(this);
	// dtor
}

void C4StartupModsDlg::DrawElement(C4TargetFacet &cgo)
{
	// draw background
	typedef C4GUI::FullscreenDialog Base;
	Base::DrawElement(cgo);
}

void C4StartupModsDlg::OnShown()
{
	// callback when shown: Start searching for games
	C4StartupDlg::OnShown();
	QueryModList();
	// Look up the newest upload time of all mods to find installed mods with an update.
	if (!updateCheckClient && onlineUpdatedAt.empty())
		QueryUpdateCheck();
	OnSec1Timer();
}

void C4StartupModsDlg::OnClosed(bool fOK)
{
	// dlg abort: return to main screen
	CancelRequest();
	if (updateCheckClient)
	{
		C4Application::Instance().InteractiveThread.RemoveProc(updateCheckClient.get());
		updateCheckClient.reset();
	}
	if (!fOK) DoBack();
}

C4GUI::Control *C4StartupModsDlg::GetDefaultControl()
{
	return nullptr;
}

C4GUI::Control *C4StartupModsDlg::GetDlgModeFocusControl()
{
	return pGameSelList;
}

void C4StartupModsDlg::QueryModList(bool loadNextPage)
{
	SetTabState(false);

	C4StartupModsListEntry *infoEntry{ nullptr };
	// New page requested? Leave the list as-is.
	if (loadNextPage && pGameSelList->GetLast() != nullptr)
	{
		infoEntry = static_cast<C4StartupModsListEntry*> (pGameSelList->GetLast());
	}
	else
	{
		// Clear the list and add an info entry.
		ClearList();
		infoEntry = new C4StartupModsListEntry(pGameSelList, nullptr, this);
	}
	infoEntry->MakeInfoEntry();

	// First, construct the 'where' part of the query.
	// Forward the filter-field to the server.
	std::string searchQueryPostfix("?");
	if (pSearchFieldEdt->GetText())
	{
		std::string searchText(pSearchFieldEdt->GetText());
		if (searchText.size() > 0)
		{
			// Sanity, escape quotes etc.
			searchText = std::regex_replace(searchText, std::regex("\""), "\\\"");
			searchText = std::regex_replace(searchText, std::regex("[ ]+"), "%20");
			searchQueryPostfix += "q=%22" + searchText + "%22&";
		}
	}

	std::vector<std::string> tagFilters;
	tagFilters.reserve(4);
	// Additional filter options set?
	if (filters.showCompatible->GetChecked())
	{
		static const std::string versionTag = GetOpenClonkVersionStringTag();
		tagFilters.push_back(versionTag);
	}
	if (filters.showPlayable->GetChecked())
	{
		tagFilters.push_back(".scenario");
	}
	if (!tagFilters.empty())
	{
		std::ostringstream os;
		for (size_t i = 0; i < tagFilters.size(); ++i)
			os << ((i == 0) ? "tags=" : ",") << tagFilters[i];
		searchQueryPostfix += os.str() + "&";
	}

	// Forward the sorting criterion to the server.
	if (!sortKeySuffix.empty())
	{
		searchQueryPostfix += "sort=" + sortKeySuffix + "&";
	}

	// Request the correct page.
	const int requestedOffset = loadNextPage ? pageInfo.currentlySkipped + pageInfo.maxResultsPerQuery: 0;
	searchQueryPostfix += "limit=" + std::to_string(pageInfo.maxResultsPerQuery) + "&skip=" + std::to_string(requestedOffset) + "&";

	// Initialize connection.
	// Abort possible running request.
	CancelRequest();
	queryWasSuccessful = false;
	postClient = std::make_unique<C4HTTPClient>();
	
	if (!postClient->Init() || !postClient->SetServer((C4StartupModsDlg::GetBaseServerURL() + "uploads" + searchQueryPostfix).c_str()))
	{
		infoEntry->OnError(std::string(LoadResStr("IDS_MODS_INVALID_SERVER")) + C4StartupModsDlg::GetBaseServerURL());
		postClient.reset();
		// Don't retry.
		queryWasSuccessful = true;
		return;
	}
	postClient->SetExpectedResponseType(C4HTTPClient::ResponseType::XML);

	// Do the actual request.
	postClient->SetNotify(&C4Application::Instance().InteractiveThread);
	C4Application::Instance().InteractiveThread.AddProc(postClient.get());
	postClient->Query(nullptr, false); // Empty query.
}

void C4StartupModsDlg::CancelRequest()
{
	if (!postClient.get()) return;
	C4Application::Instance().InteractiveThread.RemoveProc(postClient.get());
	postClient.reset();
	lastQueryEndTime = time(nullptr);
}

void C4StartupModsDlg::ClearList()
{
	autoSelectFirst = true;
	C4GUI::Element *pElem, *pNextElem = pGameSelList->GetFirst();
	while ((pElem = pNextElem))
	{
		pNextElem = pElem->GetNext();
		C4StartupModsListEntry *pEntry = static_cast<C4StartupModsListEntry *>(pElem);
		delete pEntry;
	}
}

void C4StartupModsDlg::AddToList(std::vector<XMLElementLoaderInfo> elements, ModXMLData::Source source)
{
	const bool modsDiscoveryFinished = modsDiscovery.IsDiscoveryFinished();
	for (const auto &e : elements)
	{
		C4StartupModsListEntry *pEntry = new C4StartupModsListEntry(pGameSelList, nullptr, this);
		pEntry->FromXML(e.element, source, e.id, e.name);
		// the online list knows the newest upload time
		if (source != ModXMLData::Source::Local && !pEntry->GetModXMLData().updatedAt.empty())
			onlineUpdatedAt[pEntry->GetID()] = pEntry->GetModXMLData().updatedAt;

		if (modsDiscoveryFinished && modsDiscovery.IsModInstalled(pEntry->GetID()))
		{
			C4StartupModsLocalModDiscovery::ModsInfo mod = modsDiscovery.GetModInformation(pEntry->GetID());
			pEntry->UpdateInstalledState(&mod, GetOnlineUpdatedAt(pEntry->GetID()));
		}
		else
		{
			pEntry->UpdateInstalledState(nullptr, GetOnlineUpdatedAt(pEntry->GetID()));
		}
	}
}

namespace
{
	std::string ToLower(std::string text)
	{
		std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
		return text;
	}
}

void C4StartupModsDlg::UpdateList(bool fGotReference, bool onlyWithLocalFiles)
{
	if (onlyWithLocalFiles)
	{
		SetTabState(true);

		if (postClient.get() != nullptr)
			CancelRequest();

		ClearList();
		modsDiscovery.WaitForDiscoveryFinished();

		// Load XML from mod files.
		auto lock = modsDiscovery.Lock();
		auto installedMods = modsDiscovery.GetAllModInformation();

		std::vector<XMLElementLoaderInfo> elements;
		// The elements point into these documents
		std::vector<std::unique_ptr<tinyxml2::XMLDocument>> documents;
		// The search field filters the installed mods by title and author.
		const std::string searchText = ToLower(pSearchFieldEdt->GetText() ? pSearchFieldEdt->GetText() : "");
		for (const auto & modData: installedMods)
		{
			const auto &mod = modData.second;
			const XMLElement *metadataXMLElement{ nullptr };

			// Try to read the metadata file. Show elements without file, though.
			std::ifstream metadata(mod.path + DirectorySeparator + "resource.xml", std::ifstream::in);
			if (metadata.good())
			{
				std::stringstream stream;
				stream << metadata.rdbuf();

				auto xmlDocument = std::make_unique<tinyxml2::XMLDocument>(true, WhitespaceMode);
				const std::string text = stream.str();
				xmlDocument->Parse(text.c_str(), text.size());
				if (!xmlDocument->Error())
				{
					metadataXMLElement = xmlDocument->RootElement();
					documents.push_back(std::move(xmlDocument));
				}
			}
			if (!searchText.empty())
			{
				const std::string haystack = ToLower(mod.name + " " + getSafeStringValue(metadataXMLElement, "title") + " " + getSafeStringValue(metadataXMLElement, "author"));
				if (haystack.find(searchText) == std::string::npos) continue;
			}
			elements.emplace_back(metadataXMLElement, mod.id, mod.name);
		}
		AddToList(elements, ModXMLData::Source::Local);
		SortLocalList();
		UpdateInstalledTabText();
		
		if (elements.empty())
		{
			C4StartupModsListEntry *infoEntry = new C4StartupModsListEntry(pGameSelList, nullptr, this);
			infoEntry->MakeInfoEntry();
			infoEntry->OnNoResultsFound();
		}
		// Updating the local files is always successful. Prevent automatic retries.
		queryWasSuccessful = true;
	}

	// Already running a query?
	if (postClient.get() != nullptr)
	{
		// Check whether the data has arrived yet.
		if (!postClient->isBusy())
		{
			// At this point we can assert that the info field is the last entry in the list.
			C4StartupModsListEntry *infoEntry = static_cast<C4StartupModsListEntry*> (pGameSelList->GetLast());
			assert(infoEntry != nullptr);

			if (!postClient->isSuccess())
			{
				Log(postClient->GetError());
				infoEntry->OnError(postClient->GetError());
				// Destroy client and try again later.
				CancelRequest();
				return;
			}
			queryWasSuccessful = true;

			tinyxml2::XMLDocument xmlDocument(true, WhitespaceMode);
			xmlDocument.Parse(postClient->getResultString());
			std::cout << postClient->getResultString() << std::endl;

			if (xmlDocument.Error() || xmlDocument.RootElement() == nullptr)
			{
				Log(xmlDocument.ErrorStr());
				CancelRequest();
				infoEntry->OnError(xmlDocument.ErrorStr());
				return;
			}
			const XMLElement *root = xmlDocument.RootElement();
			assert(strcmp(root->Name(), "root") == 0);

			// Parse pagination data.
			pageInfo.totalResults = pageInfo.currentlySkipped = 0;
			const XMLElement *meta = root->FirstChildElement("meta");
			if (meta != nullptr)
			{
				try
				{
					pageInfo.totalResults = std::stoi(getSafeStringValue(meta, "total", "0"));
					pageInfo.currentlySkipped = std::stoi(getSafeStringValue(meta, "skip", "0"));
				}
				catch (...) {}
			}
			const XMLElement* resources = root->FirstChildElement("resources");
			const char* resourceElementName = "item";
			std::vector<XMLElementLoaderInfo> elements;
			for (const XMLElement* e = resources ? resources->FirstChildElement(resourceElementName) : nullptr; e != nullptr; e = e->NextSiblingElement(resourceElementName))
			{
				// Ignore empty elements.
				if (e->FirstChild() == nullptr)
					continue;
				elements.push_back(e);
			}
			AddToList(elements, ModXMLData::Source::Overview);

			// Nothing found? Notify!
			if (elements.empty())
				infoEntry->OnNoResultsFound();
			else if (pageInfo.getCurrentPage() < pageInfo.getTotalPages())
			{
				infoEntry->ShowPageInfo(pageInfo.getCurrentPage(), pageInfo.getTotalPages(), pageInfo.totalResults);
				pGameSelList->RemoveElement(infoEntry);
				pGameSelList->AddElement(infoEntry);
			}
			else
				delete infoEntry;

			CancelRequest();
		}
	}
	else // Not running a query.
	{
		if (!queryWasSuccessful && lastQueryEndTime + QueryRetryTimeout < time(nullptr)) // Last query failed?
		{
			QueryModList();
			return;
		}
	}
	
	pGameSelList->FreezeScrolling();
	
	// Refresh the "installed" state of all entries after new discovery.
	bool reloadInstalled = false;
	if (requiredSyncWithDiscovery)
	{
		requiredSyncWithDiscovery = false;
		UpdateInstalledTabText();
		// mods were installed or removed: the installed tab needs a new list
		reloadInstalled = showingInstalled && !onlyWithLocalFiles;
		if (!reloadInstalled)
			RefreshInstalledStates();
	}

	// show the details of the first mod of a new list until another one is selected
	// (not after loading another page, which would scroll back to the top)
	if (autoSelectFirst && !pGameSelList->GetSelectedItem())
	{
		auto *first = static_cast<C4StartupModsListEntry *>(pGameSelList->GetFirst());
		if (first && !first->IsInfoEntry())
		{
			pGameSelList->SelectEntry(first, false);
			autoSelectFirst = false;
		}
	}

	// done; selection might have changed
	pGameSelList->UnFreezeScrolling();
	if (reloadInstalled)
		UpdateList(false, true);
	else
		UpdateSelection();
}

void C4StartupModsDlg::SortLocalList()
{
	if (sortKeySuffix.empty()) return;
	const bool descending = sortKeySuffix.front() == '-';
	const bool byDate = sortKeySuffix.find("updatedAt") != std::string::npos;
	struct SortInfo { bool descending, byDate; } info{ descending, byDate };
	pGameSelList->SortElements([](const C4GUI::Element *pEl1, const C4GUI::Element *pEl2, void *par) -> int32_t
	{
		const SortInfo &info = *static_cast<SortInfo *>(par);
		const auto *e1 = static_cast<const C4StartupModsListEntry *>(pEl1), *e2 = static_cast<const C4StartupModsListEntry *>(pEl2);
		if (e1->IsInfoEntry() || e2->IsInfoEntry()) return e1->IsInfoEntry() ? -1 : 1;
		const std::string a = info.byDate ? e1->GetModXMLData().updatedAt : ToLower(e1->GetTitle());
		const std::string b = info.byDate ? e2->GetModXMLData().updatedAt : ToLower(e2->GetTitle());
		const int cmp = a.compare(b);
		// the list puts elements with a positive result first
		return info.descending ? cmp : -cmp;
	}, &info);
}

void C4StartupModsDlg::UpdateSelection()
{
	UpdateDetails();
}

void C4StartupModsDlg::OnThreadEvent(C4InteractiveEventType eEvent, void *pEventData)
{
	// the dialog stays alive for a while after it was left
	if (!IsShown()) return;
	CheckUpdateCheckResult();
	UpdateList(true);
}

void C4StartupModsDlg::CheckUpdateAll()
{
	// Wait for the discovery (in the same thread here).
	modsDiscovery.WaitForDiscoveryFinished();
	auto lock = modsDiscovery.Lock();

	const auto & allInstalledMods = modsDiscovery.GetAllModInformation();

	if (allInstalledMods.empty())
	{
		C4Application::Instance().pGUI->ShowMessageModal(LoadResStr("IDS_MODS_NOUPDATEALL_NOMODS"), LoadResStr("IDS_MODS_NOUPDATEALL"), C4GUI::MessageDialog::btnOK, C4GUI::Ico_Error);
		return;
	}

	if (downloader.get() != nullptr)
		downloader.reset();
	downloader = std::make_unique<C4StartupModsDownloader>(this, nullptr);

	for (const auto & pair : allInstalledMods)
	{
		const std::string &modID = pair.first;
		const std::string &name = pair.second.name;

		downloader->AddModToQueue(modID, name);
	}

	downloader->RequestConfirmation();
}

void C4StartupModsDlg::CheckRemoveMod()
{
	C4StartupModsListEntry *selected = static_cast<C4StartupModsListEntry*>(pGameSelList->GetSelectedItem());
	if (selected == nullptr) return;
	if (selected->IsInfoEntry()) return;

	std::string confirmationMessage = FormatString(LoadResStr("IDS_MODS_UNINSTALL_CONFIRM"), selected->GetTitle().c_str());
	auto *callbackHandler = new C4GUI::CallbackHandler<C4StartupModsDlg>(this, &C4StartupModsDlg::OnConfirmRemoveMod);
	auto *dialog = new C4GUI::ConfirmationDialog(confirmationMessage.c_str(), LoadResStr("IDS_MODS_UNINSTALL"), callbackHandler, C4GUI::MessageDialog::btnYesNo, false, C4GUI::Icons::Ico_Confirm);
	GetScreen()->ShowRemoveDlg(dialog);
}

void C4StartupModsDlg::OnConfirmRemoveMod(C4GUI::Element *element)
{
	C4StartupModsListEntry *selected = static_cast<C4StartupModsListEntry*>(pGameSelList->GetSelectedItem());
	if (selected == nullptr || selected->IsInfoEntry()) return;
	if (!selected->IsInstalled()) return;

	// Needs to have all infos for removing the mod.
	modsDiscovery.WaitForDiscoveryFinished();
	if (!modsDiscovery.IsModInstalled(selected->GetID())) return;
	const auto &mod = modsDiscovery.GetModInformation(selected->GetID());

	if (!EraseDirectory(mod.path.c_str()))
	{
		std::string errorMessage;
#ifdef _WIN32
		auto dw = GetLastError();
		LPSTR messageBuffer = nullptr;
		size_t size = FormatMessageA(
			FORMAT_MESSAGE_ALLOCATE_BUFFER |
			FORMAT_MESSAGE_FROM_SYSTEM |
			FORMAT_MESSAGE_IGNORE_INSERTS,
			NULL,
			dw,
			MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
			(LPSTR)&messageBuffer,
			0, NULL);

		errorMessage = std::string("||") + std::string(messageBuffer, size);
#endif
		C4Application::Instance().pGUI->ShowMessageModal((std::string(LoadResStr("IDS_MODS_NOUNINSTALL_REMOVEFAILED")) + errorMessage).c_str(), LoadResStr("IDS_MODS_NOUNINSTALL"), C4GUI::MessageDialog::btnOK, C4GUI::Ico_Error);
	}
	else
	{
		modsDiscovery.RemoveMod(selected->GetID());
		QueueSyncWithDiscovery();
	}
}

bool C4StartupModsDlg::DoOK()
{
	if (GetFocus() == pSearchFieldEdt)
	{
		ReloadCurrentTab();
		return true;
	}
	// get currently selected item
	C4GUI::Element *pSelection = pGameSelList->GetSelectedItem();
	std::string strNoJoin(LoadResStr("IDS_MODS_NOINSTALL"));

	if (!pSelection)
	{
		// no ref selected: Oh noes!
		C4Application::Instance().pGUI->ShowMessageModal(
		  LoadResStr("IDS_MODS_NOINSTALL_NOMOD"),
		  strNoJoin.c_str(),
		  C4GUI::MessageDialog::btnOK,
		  C4GUI::Ico_Error);
		return true;
	}
	else // Show confirmation dialogue.
	{
		auto *elem = static_cast<C4StartupModsListEntry*> (pSelection);
		if (elem->IsInfoEntry())
		{
			if (postClient.get() != nullptr) return false;
			// Next page? Only the "show more" entry of the online list loads one.
			if (!elem->IsPageEntry() || showingInstalled) return false;
			if (pageInfo.getCurrentPage() >= pageInfo.getTotalPages()) return false;
			QueryModList(true);
			return true;
		}
		if (elem->GetID().empty()) return false;

		if (downloader.get() != nullptr)
			downloader.reset();
		downloader = std::make_unique<C4StartupModsDownloader>(this, elem);
		downloader->RequestConfirmation();
	}
	return true;
}

bool C4StartupModsDlg::DoBack()
{
	// abort dialog: Back to main
	C4Startup::Get()->SwitchDialog(C4Startup::SDID_Back);
	return true;
}

bool C4StartupModsDlg::KeyRefresh()
{
	if (!postClient.get())
		DoRefresh();
	return true;
}

void C4StartupModsDlg::DoRefresh()
{
	// restart server query, or reload the installed mods
	ReloadCurrentTab();
}

void C4StartupModsDlg::OnSec1Timer()
{
	// no updates if dialog is inactive (e.g., because a join password dlg is shown!)
	if (!IsActive(true))
		return;

	CheckUpdateCheckResult();
	UpdateList(false);
}


void C4StartupModsDlg::OnSortComboFill(C4GUI::ComboBox_FillCB *pFiller)
{
	int32_t counter = 0;
	for (auto & option : sortingOptions)
	{
		// The labels were already translated earlier.
		pFiller->AddEntry(option.titleAsc, counter++);
		pFiller->AddEntry(option.titleDesc, counter++);
	}
}

bool C4StartupModsDlg::OnSortComboSelChange(C4GUI::ComboBox *pForCombo, int32_t idNewSelection)
{
	const size_t selected = idNewSelection / 2;
	const bool descending = idNewSelection % 2 == 1;
	const std::string newSortKeySuffix = std::string(descending ? "-" : "") + sortingOptions[selected].key;
	if (newSortKeySuffix == sortKeySuffix) return true;
	sortKeySuffix = newSortKeySuffix;
	// Update label.
	const char *sortLabel = descending ? sortingOptions[selected].titleDesc : sortingOptions[selected].titleAsc;
	pForCombo->SetText(sortLabel);
	// Refresh view.
	ReloadCurrentTab();
	return true;
}

bool C4StartupModsDlg::SetSubscreen(const char *toScreen)
{
	std::string modID(toScreen);
	if (modID.empty()) return false;

	if (downloader.get() != nullptr)
		downloader.reset();

	downloader = std::make_unique<C4StartupModsDownloader>(this, nullptr);

	std::stringstream ss(modID);
	while (std::getline(ss, modID, '-'))
		if (!modID.empty())
			downloader->AddModToQueue(modID, "???");

	downloader->RequestConfirmation();
	return true;
}
