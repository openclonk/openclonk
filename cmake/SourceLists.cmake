# OpenClonk, http://www.openclonk.org
#
# Copyright (c) 2009-2018, The OpenClonk Team and contributors
#
# Distributed under the terms of the ISC license; see accompanying file
# "COPYING" for details.
#
# "Clonk" is a registered trademark of Matthes Bender, used with permission.
# See accompanying file "TRADEMARK" for details.
#
# To redistribute this file separately, substitute the full license texts
# for the above references.

############################################################################
# Generated source files
############################################################################
if(NOT CMAKE_CROSSCOMPILING)
	add_executable(oc-licenses-into-code tools/generate_license_headers.cpp)
	if(NOT C4GROUP_TOOL_ONLY)
		set_target_properties(oc-licenses-into-code PROPERTIES EXCLUDE_FROM_ALL ON)
	endif()
endif()

set(OC_LICENSE_LIST
	TRADEMARK "Clonk Trademark"
	COPYING "OpenClonk Engine Engine License"
	planet/COPYING "OpenClonk Game Content License"
	licenses/xiph.txt "OGG Library"
	licenses/getopt.txt "Getopt Library"
	licenses/apache.txt "Various Libraries"
	licenses/LGPL.txt "Various Libraries"
	thirdparty/pcg/pcg_random.hpp "PCG Random number generator"
	thirdparty/timsort/README.rst "Timsort"
	thirdparty/tinyxml2/LICENSE.txt "TinyXML-2"
)
if(HAVE_BACKWARD)
	list(APPEND OC_LICENSE_LIST thirdparty/backward-cpp/LICENSE.txt "backward-cpp Stack Trace Pretty Printer")
endif()

set(OC_LICENSES ${CMAKE_CURRENT_BINARY_DIR}/OCLicenses.cpp)
add_custom_command(
	OUTPUT ${OC_LICENSES}
	COMMENT "Generating OCLicenses.cpp"
	COMMAND ${native_oc-licenses-into-code} ${OC_LICENSES} ${OC_LICENSE_LIST}
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
	DEPENDS COPYING TRADEMARK planet/COPYING ${native_oc-licenses-into-code}
)

############################################################################
# Mac OS bundle resources
############################################################################
if(APPLE)
	list(APPEND OC_BUNDLE_RESOURCES
		src/res/oc.icns
		src/res/ocd.icns src/res/ocf.icns src/res/ocg.icns
		src/res/C4P.icns src/res/ocs.icns src/res/ocu.icns
	)
	set_source_files_properties(
		${OC_BUNDLE_RESOURCES}
		PROPERTIES MACOSX_PACKAGE_LOCATION Resources
	)
endif()

############################################################################
# Target source lists
############################################################################
# OC_CLONK_SOURCES: Sources for OpenClonk that are needed by every build.
# OC_SYSTEM_SOURCES: Sources for OpenClonk that are only needed by specific
# 	platforms.
# OC_GUI_SOURCES: Sources that are only needed by GUI applications.
set(OC_LIBOPENCLONK_SOURCES
	src/C4Include.cpp
	src/c4group/C4Extra.cpp
	src/c4group/C4Extra.h
	src/control/C4PlayerInfoConflicts.cpp
	src/graphics/Bitmap256.cpp
	src/graphics/Bitmap256.h
	src/graphics/CSurface8.cpp
	src/graphics/CSurface8.h
	src/graphics/StdPNG.cpp
	src/graphics/StdPNG.h
	src/gui/C4Folder.cpp
	src/gui/C4Folder.h
	src/landscape/C4MapScriptAlgo.cpp
	src/landscape/C4MassMover.cpp
	src/landscape/C4MassMover.h
	src/landscape/C4MaterialList.cpp
	src/landscape/C4MaterialList.h
	src/landscape/C4ScenarioValue.cpp
	src/landscape/C4Scenario.cpp
	src/landscape/C4Scenario.h
	src/landscape/C4ScenarioSection.cpp
	src/landscape/C4TextureShape.cpp
	src/landscape/C4TextureShape.h
	src/lib/C4NameList.cpp
	src/lib/C4NameList.h
	src/lib/C4Stat.cpp
	src/lib/C4Stat.h
	src/lib/StdMeshMath.cpp
	src/lib/StdMeshMath.h
	src/network/C4Network2Discover.cpp
	src/network/C4Network2Discover.h
	src/object/C4Action.cpp
	src/object/C4FindObject.cpp
	src/object/C4FindObject.h
	src/object/C4Id.cpp
	src/object/C4Id.h
	src/object/C4InfoCore.cpp
	src/object/C4InfoCore.h
	src/object/C4Movement.cpp
	src/object/C4ObjectPtr.cpp
	src/object/C4ObjectPtr.h
	src/object/C4Sector.cpp
	src/object/C4Sector.h
	src/object/C4Shape.cpp
	src/object/C4Shape.h
	src/c4group/C4Components.h
	src/c4group/C4Language.cpp
	src/c4group/C4Language.h
	src/config/C4Config.h
	src/config/C4Constants.h
	src/config/C4Reloc.cpp
	src/config/C4Reloc.h
	src/control/C4Control.h
	src/control/C4GameControl.cpp
	src/control/C4GameControl.h
	src/control/C4GameParameters.cpp
	src/control/C4GameParameters.h
	src/control/C4GameSave.cpp
	src/control/C4GameSave.h
	src/control/C4PlayerControl.h
	src/control/C4PlayerInfo.cpp
	src/control/C4PlayerInfo.h
	src/control/C4Record.cpp
	src/control/C4Record.h
	src/control/C4RoundResults.cpp
	src/control/C4RoundResults.h
	src/control/C4Teams.cpp
	src/control/C4Teams.h
	src/editor/C4ConsoleGUI.h
	src/editor/C4Console.h
	src/editor/C4EditCursor.h
	src/editor/C4EditorDefinitionTree.h
	src/editor/C4ObjectListDlg.h
	src/editor/C4ToolsDlg.h
	src/editor/C4ViewportWindow.h
	src/game/C4Application.h
	src/game/C4DebugControl.h
	src/game/C4ScriptInspection.h
	src/game/C4StateDigest.h
	src/game/C4FullScreen.cpp
	src/game/C4FullScreen.h
	src/game/C4Game.h
	src/game/C4GameScript.h
	src/game/C4GameVersion.h
	src/game/C4GraphicsSystem.h
	src/game/C4Physics.h
	src/game/C4Planet.h
	src/game/C4PlanetGeometry.h
	src/game/C4ViewProjection.h
	src/game/C4Viewport.h
	src/graphics/C4DrawT.cpp
	src/graphics/C4DrawT.h
	src/graphics/C4Draw.h
	src/graphics/C4Facet.cpp
	src/graphics/C4FacetEx.cpp
	src/graphics/C4FacetEx.h
	src/graphics/C4Facet.h
	src/graphics/C4FontLoader.h
	src/graphics/C4GraphicsResource.h
	src/graphics/C4Shader.h
	src/graphics/C4Surface.h
	src/gui/C4ChatDlg.cpp
	src/gui/C4ChatDlg.h
	src/gui/C4DownloadDlg.cpp
	src/gui/C4DownloadDlg.h
	src/gui/C4FileSelDlg.cpp
	src/gui/C4FileSelDlg.h
	src/gui/C4GameDialogs.cpp
	src/gui/C4GameDialogs.h
	src/gui/C4GameLobby.h
	src/gui/C4GameMessage.cpp
	src/gui/C4GameMessage.h
	src/gui/C4GameOptions.cpp
	src/gui/C4GameOptions.h
	src/gui/C4GameOverDlg.cpp
	src/gui/C4GameOverDlg.h
	src/gui/C4GfxErrorDlg.cpp
	src/gui/C4GfxErrorDlg.h
	src/gui/C4GuiButton.cpp
	src/gui/C4GuiCheckBox.cpp
	src/gui/C4GuiComboBox.cpp
	src/gui/C4GuiContainers.cpp
	src/gui/C4Gui.cpp
	src/gui/C4GuiEdit.cpp
	src/gui/C4Gui.h
	src/gui/C4GuiDialogWindow.h
	src/gui/C4GuiFacets.h
	src/gui/C4GuiLabels.cpp
	src/gui/C4GuiListBox.cpp
	src/gui/C4GuiMenu.cpp
	src/gui/C4GuiTabular.cpp
	src/gui/C4KeyboardInput.h
	src/gui/C4LoaderScreen.cpp
	src/gui/C4LoaderScreen.h
	src/gui/C4MainMenu.cpp
	src/gui/C4MainMenu.h
	src/gui/C4Menu.cpp
	src/gui/C4Menu.h
	src/gui/C4MessageBoard.h
	src/gui/C4MessageInput.cpp
	src/gui/C4MessageInput.h
	src/gui/C4MouseControl.cpp
	src/gui/C4MouseControl.h
	src/gui/C4PlayerInfoListBox.cpp
	src/gui/C4PlayerInfoListBox.h
	src/gui/C4Scoreboard.cpp
	src/gui/C4Scoreboard.h
	src/gui/C4ScriptGuiWindow.cpp
	src/gui/C4ScriptGuiWindow.h
	src/gui/C4Startup.h
	src/gui/C4UpperBoard.cpp
	src/gui/C4UpperBoard.h
	src/landscape/fow/C4FoW.h
	src/landscape/fow/C4FoWAmbient.h
	src/landscape/fow/C4FoWRegion.h
	src/landscape/C4Landscape.h
	src/landscape/C4LandscapeRender.h
	src/landscape/C4Map.cpp
	src/landscape/C4MapCreatorS2.cpp
	src/landscape/C4MapCreatorS2.h
	src/landscape/C4Map.h
	src/landscape/C4MapScript.cpp
	src/landscape/C4MapScript.h
	src/landscape/C4Material.cpp
	src/landscape/C4Material.h
	src/landscape/C4Particles.h
	src/landscape/C4PathFinder.cpp
	src/landscape/C4PathFinder.h
	src/landscape/C4PXS.cpp
	src/landscape/C4PXS.h
	src/landscape/C4Sky.h
	src/landscape/C4SolidMask.cpp
	src/landscape/C4SolidMask.h
	src/landscape/C4Texture.cpp
	src/landscape/C4Texture.h
	src/landscape/C4TransferZone.cpp
	src/landscape/C4TransferZone.h
	src/landscape/C4Weather.cpp
	src/landscape/C4WeatherSimulation.cpp
	src/landscape/C4Weather.h
	src/lib/C4Rect.cpp
	src/lib/C4Rect.h
	src/lib/StdAdaptors.h
	src/lib/StdColors.h
	src/lib/StdMesh.h
	src/lib/StdMeshLoaderBinaryChunks.cpp
	src/lib/StdMeshLoaderBinaryChunks.h
	src/lib/StdMeshLoaderBinary.cpp
	src/lib/StdMeshLoaderDataStream.h
	src/lib/StdMeshLoader.cpp
	src/lib/StdMeshLoader.h
	src/lib/StdMeshLoaderXml.cpp
	src/lib/StdMeshMaterial.h
	src/lib/StdMeshUpdate.h
	src/network/C4Client.cpp
	src/network/C4Client.h
	src/network/C4ControlPreSend.h
	src/network/C4GameControlNetwork.cpp
	src/network/C4GameControlNetwork.h
	src/network/C4HTTP.cpp
	$<$<BOOL:${OC_PLATFORM_WEB}>:src/network/C4HTTPWeb.cpp>
	src/network/C4HTTP.h
	src/network/C4InteractiveThread.cpp
	src/network/C4InteractiveThread.h
	src/network/C4League.cpp
	src/network/C4League.h
	src/network/C4Network2Client.cpp
	src/network/C4Network2Client.h
	src/network/C4Network2Dialogs.cpp
	src/network/C4Network2Dialogs.h
	src/network/C4Network2.h
	src/network/C4Network2IO.cpp
	src/network/C4Network2IO.h
	src/network/C4Network2IRC.cpp
	src/network/C4Network2IRC.h
	src/network/C4Network2Players.cpp
	src/network/C4Network2Players.h
	src/network/C4Network2Reference.cpp
	src/network/C4Network2Reference.h
	src/network/C4Network2Res.cpp
	src/network/C4Network2ResDlg.cpp
	src/network/C4Network2Res.h
	src/network/C4Network2Stats.cpp
	src/network/C4Network2Stats.h
	src/network/C4Packet2.cpp
	src/network/C4PacketBase.h
	src/object/C4Command.cpp
	src/object/C4Command.h
	src/object/C4DefGraphics.cpp
	src/object/C4DefGraphics.h
	src/object/C4Def.h
	src/object/C4DefList.cpp
	src/object/C4DefList.h
	src/object/C4GameObjects.cpp
	src/object/C4GameObjects.h
	src/object/C4IDList.cpp
	src/object/C4IDList.h
	src/object/C4MeshAnimation.cpp
	src/object/C4MeshAnimation.h
	src/object/C4MeshDenumerator.cpp
	src/object/C4MeshDenumerator.h
	src/object/C4ObjectCom.cpp
	src/object/C4ObjectCom.h
	src/object/C4ObjectCommand.cpp
	src/object/C4ObjectContents.cpp
	src/object/C4Object.cpp
	src/object/C4Object.h
	src/object/C4ObjectHandle.h
	src/object/C4ObjectAction.cpp
	src/object/C4ObjectInfo.cpp
	src/object/C4ObjectInfo.h
	src/object/C4ObjectInfoList.cpp
	src/object/C4ObjectInfoList.h
	src/object/C4ObjectList.cpp
	src/object/C4ObjectList.h
	src/object/C4ObjectMenu.cpp
	src/object/C4ObjectMenu.h
	src/object/C4ObjectMenuLogic.cpp
	src/object/C4ObjectOCF.cpp
	src/object/C4ObjectPhysics.cpp
	src/object/C4ObjectRank.cpp
	src/object/C4ObjectVisibility.cpp
	src/platform/C4App.h
	src/platform/C4FileMonitor.cpp
	src/platform/C4FileMonitor.h
	src/platform/C4GamePadCon.h
	src/platform/C4MusicFile.h
	src/platform/C4MusicSystem.h
	src/platform/C4SoundLoaders.h
	src/platform/C4SoundIncludes.h
	src/platform/C4SoundInstance.h
	src/platform/C4SoundModifiers.h
	src/platform/C4SoundSystem.h
	src/platform/C4KeyCodes.h
	src/platform/C4Window.h
	src/platform/C4windowswrapper.h
	src/platform/PlatformAbstraction.h
	src/platform/StdSync.h
	src/player/C4Achievement.cpp
	src/player/C4Achievement.h
	src/player/C4Player.cpp
	src/player/C4Player.h
	src/player/C4PlayerList.cpp
	src/player/C4PlayerList.h
	src/player/C4RankSystem.cpp
	src/player/C4RankSystem.h
	src/player/C4ScenarioParameters.cpp
	src/player/C4ScenarioParameters.h
	src/script/C4AulDebug.cpp
	src/script/C4AulDebug.h
	thirdparty/timsort/sort.h
	src/lib/C4LogBuf.cpp
	src/lib/C4LogBuf.h
	src/lib/StdResStr2.cpp
	src/lib/C4Log.h
)

set(OC_CLONK_SOURCES
	src/lib/C4Log.cpp
	src/C4Include.cpp
	src/C4Include.h
	src/C4Prototypes.h
	${CMAKE_CURRENT_BINARY_DIR}/C4Version.h
	src/config/C4Config.cpp
	src/control/C4Control.cpp
	src/control/C4PlayerControl.cpp
	src/editor/C4Console.cpp
	src/editor/C4EditCursor.cpp
	src/editor/C4EditorDefinitionTree.cpp
	src/editor/C4ObjectListDlg.cpp
	src/editor/C4ToolsDlg.cpp
	src/editor/C4ViewportWindow.cpp
	src/game/C4Application.cpp
	src/game/C4DebugControl.cpp
	src/game/C4ScriptInspection.cpp
	src/game/C4StateDigest.cpp
	src/game/C4DefLoader.cpp
	src/game/C4DefLoader.h
	src/game/C4Game.cpp
	src/game/C4GameTick.cpp
	src/game/C4ObjectPresentation.cpp
	src/game/C4ObjectPresentation.h
	src/game/C4PlayerHost.cpp
	src/game/C4PlayerHost.h
	src/game/C4Simulation.cpp
	src/game/C4Simulation.h
	src/game/C4SimulationClock.h
	src/game/C4GameScript.cpp
	src/game/C4GraphicsSystem.cpp
	src/game/C4MultiMouse.cpp
	src/game/C4MultiMouse.h
	src/game/C4Planet.cpp
	src/game/C4ViewProjection.cpp
	src/game/C4Viewport.cpp
	src/graphics/C4Draw.cpp
	src/graphics/C4FontLoader.cpp
	src/graphics/C4GraphicsResource.cpp
	src/graphics/C4Shader.cpp
	src/graphics/C4Surface.cpp
	src/graphics/C4SurfaceLoaders.cpp
	src/gui/C4GameLobby.cpp
	src/gui/C4GuiDialogs.cpp
	src/gui/C4KeyboardInput.cpp
	src/gui/C4MessageBoard.cpp
	src/gui/C4Startup.cpp
	src/landscape/fow/C4FoW.cpp
	src/landscape/fow/C4FoWAmbient.cpp
	src/landscape/fow/C4FoWRegion.cpp
	src/landscape/C4Landscape.cpp
	src/landscape/C4LandscapeRender.cpp
	src/landscape/C4Particles.cpp
	src/landscape/C4Sky.cpp
	src/lib/StdMesh.cpp
	src/lib/StdMeshMaterial.cpp
	src/lib/StdMeshUpdate.cpp
	src/network/C4Network2.cpp
	src/object/C4Def.cpp
	src/object/C4DefLoadContext.h
	src/object/C4DefScript.cpp
	src/object/C4ObjectGraphics.cpp
	src/object/C4ObjectScript.cpp
	src/platform/C4App.cpp
	src/platform/C4GamePadCon.cpp
	src/platform/C4MusicFile.cpp
	src/platform/C4MusicSystem.cpp
	src/platform/C4RawMouse.cpp
	src/platform/C4RawMouse.h
	src/platform/C4SoundLoaders.cpp
	src/platform/C4SoundInstance.cpp
	src/platform/C4SoundModifiers.cpp
	src/platform/C4SoundSystem.cpp
	src/platform/PlatformAbstraction.cpp
)

set(OC_GUI_SOURCES
	src/gui/C4StartupAboutDlg.cpp
	src/gui/C4StartupAboutDlg.h
	src/gui/C4StartupLegalDlg.cpp
	src/gui/C4StartupLegalDlg.h
	src/gui/C4StartupMainDlg.cpp
	src/gui/C4StartupMainDlg.h
	src/gui/C4StartupNetDlg.cpp
	src/gui/C4StartupNetDlg.h
	src/gui/C4StartupModsDlg.cpp
	src/gui/C4StartupModsDlg.h
	src/gui/C4StartupOptionsDlg.cpp
	src/gui/C4StartupOptionsDlg.h
	src/gui/C4StartupPlrSelDlg.cpp
	src/gui/C4StartupPlrSelDlg.h
	src/gui/C4StartupScenSelDlg.cpp
	src/gui/C4StartupScenSelDlg.h
	src/platform/C4AppSDL.cpp
	src/platform/C4WindowSDL.cpp
	src/graphics/C4DrawGL.cpp
	src/graphics/C4DrawGLCtx.cpp
	src/graphics/C4DrawGL.h
	src/graphics/C4DrawMeshGL.cpp
	src/landscape/fow/C4FoWBeam.cpp
	src/landscape/fow/C4FoWBeam.h
	src/landscape/fow/C4FoWLight.cpp
	src/landscape/fow/C4FoWLight.h
	src/landscape/fow/C4FoWLightSection.cpp
	src/landscape/fow/C4FoWLightSection.h
	src/landscape/fow/C4FoWDrawStrategy.cpp
	src/landscape/fow/C4FoWDrawStrategy.h
	src/landscape/fow/C4FoWBeamTriangle.h
)

if(WITH_QT_EDITOR)
	qt6_add_resources(qt_editor_resources "src/editor/resource.qrc")
	list(APPEND OC_GUI_SOURCES
		src/editor/C4PropertyPath.cpp
		src/editor/C4PropertyPath.h
		src/editor/C4ConsoleQt.cpp
		src/editor/C4ConsoleQt.h
		src/editor/C4ConsoleQtState.cpp
		src/editor/C4ConsoleQtState.h
		src/editor/C4ConsoleQtShapes.cpp
		src/editor/C4ConsoleQtShapes.h
		src/editor/C4ConsoleQtPropListViewer.cpp
		src/editor/C4ConsoleQtPropListViewer.h
		src/editor/C4ConsoleQtObjectListViewer.cpp
		src/editor/C4ConsoleQtObjectListViewer.h
		src/editor/C4ConsoleQtDefinitionListViewer.cpp
		src/editor/C4ConsoleQtDefinitionListViewer.h
		src/editor/C4ConsoleQtViewport.cpp
		src/editor/C4ConsoleQtViewport.h
		src/editor/C4ConsoleQtNewScenario.cpp
		src/editor/C4ConsoleQtNewScenario.h
		src/editor/C4ConsoleQtNewScenario.ui
		src/editor/C4ConsoleQtLocalizeString.cpp
		src/editor/C4ConsoleQtLocalizeString.h
		src/editor/C4ConsoleQtLocalizeString.ui
		src/editor/C4ConsoleQtLocalizeOverview.cpp
		src/editor/C4ConsoleQtLocalizeOverview.h
		src/editor/C4ConsoleQtLocalizeOverview.ui
		src/editor/C4ConsoleQtMainWindow.ui
		src/editor/resource.qrc
		${qt_editor_resources}
	)
endif()

set(MAPE_BASE_SOURCES
	src/landscape/C4ScenarioValue.cpp
	src/C4Include.cpp
	src/landscape/C4MapCreatorS2.cpp
	src/landscape/C4MapCreatorS2.h
	src/landscape/C4MapScriptAlgo.cpp
	src/landscape/C4MapScript.cpp
	src/landscape/C4MapScript.h
	src/landscape/C4Material.cpp
	src/landscape/C4Material.h
	src/landscape/C4Texture.cpp
	src/landscape/C4Texture.h
	src/landscape/C4Scenario.cpp
	src/landscape/C4Scenario.h
	src/graphics/Bitmap256.cpp
	src/graphics/Bitmap256.h
	src/graphics/CSurface8.cpp
	src/graphics/CSurface8.h
	src/lib/C4NameList.cpp
	src/lib/C4NameList.h
	src/lib/C4Rect.cpp
	src/lib/C4Rect.h
	src/object/C4Id.cpp
	src/object/C4Id.h
	src/script/C4ScriptStandaloneStubs.cpp
)

set(MAPE_SOURCES
	src/mape/MapeCodeEditor.cpp
	src/mape/MapeCodeEditor.h
	src/mape/MapeDiskView.cpp
	src/mape/MapeDiskView.h
	src/mape/MapeEngine.cpp
	src/mape/MapeEngine.h
	src/mape/MapeHighlighter.cpp
	src/mape/MapeHighlighter.h
	src/mape/MapeMatTexView.cpp
	src/mape/MapeMatTexView.h
	src/mape/MapePreferences.cpp
	src/mape/MapePreferences.h
	src/mape/MapePreviewWidget.cpp
	src/mape/MapePreviewWidget.h
	src/mape/MapeStubs.cpp
	src/object/C4DefScript.cpp
	src/mape/MapeWindow.cpp
	src/mape/MapeWindow.h
	src/mape/main.cpp
)

# Platform-specific sources
set(OC_SYSTEM_SOURCES
	src/game/ClonkMain.cpp
)
if(APPLE)
	list(APPEND OC_SYSTEM_SOURCES
		src/platform/C4AppMac.mm
		src/platform/C4FileMonitorMac.mm
		src/platform/ObjectiveCAssociated.h
	)
	list(APPEND OC_GUI_SOURCES ${OC_BUNDLE_RESOURCES})
endif()
if(WIN32)
	list(APPEND OC_SYSTEM_SOURCES
		src/platform/C4CrashHandlerWin32.cpp
	)
	list(APPEND OC_GUI_SOURCES
		src/res/engine.rc
		src/res/resource.h
	)
	configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/res/openclonk.manifest" "${CMAKE_CURRENT_BINARY_DIR}/openclonk.manifest" COPYONLY)
endif()

if(WITH_AUTOMATIC_UPDATE)
	list(APPEND OC_GUI_SOURCES
		src/gui/C4UpdateDlg.cpp
		src/gui/C4UpdateDlg.h
	)
endif()

if(PROJECT_FOLDERS)
	source_group("Core" src/.*)
	source_group("Platform abstraction" src/platform/.*)
	source_group("Utility" src/lib/.*)
	source_group("C4Group" src/c4group/.*)
	source_group("Graphics" src/graphics/.*)
	source_group("GUI" src/gui/.*)
	source_group("Network" src/network/.*)
	source_group("Object" src/object/.*)
	source_group("Landscape" src/landscape/.*)
	source_group("Player" src/player/.*)
	source_group("Script" REGULAR_EXPRESSION .*script/.*)
	source_group("Config" src/config/.*)
	source_group("Control" src/control/.*)
	source_group("Editing" src/editor/.*)
	source_group("Mape" src/mape/.*)
endif()
