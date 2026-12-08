/*
 * OpenClonk, http://www.openclonk.org
 *
 * Copyright (c) 2005-2009, Armin Burgmeier
 * Copyright (c) 2013-2026, The OpenClonk Team and contributors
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

#ifndef INC_MAPE_WINDOW_H
#define INC_MAPE_WINDOW_H

#include "mape/MapeEngine.h"
#include "mape/MapePreferences.h"

#include <QMainWindow>
#include <QSettings>
#include <QString>

#include <thread>

class QAction;
class MapeCodeEditor;
class MapeDiskView;
class MapeMatTexView;
class MapePreviewWidget;

class MapeWindow : public QMainWindow
{
	Q_OBJECT

public:
	explicit MapeWindow(const QStringList &args, QWidget *parent = nullptr);
	~MapeWindow() override;

	bool openFile(const QString &filepath);
	bool saveFile(const QString &filepath);

protected:
	void closeEvent(QCloseEvent *event) override;

private slots:
	void onFileNew();
	void onFileOpen();
	void onFileSave();
	void onFileSaveAs();
	void onEditPreferences();
	void onHelpAbout();
	void onMaterialGroupActivated(C4Group *materialGroup, C4Group *overloadGroup, C4Group *rootGroup, const QString &materialPath);
	void onDiskViewError(const QString &message);
	void scheduleRender();

private:
	void setupMenusAndToolbar();
	void applyPreferences();
	bool confirmClose();
	void updateWindowTitle();
	void setCurrentFilePath(const QString &filepath);
	void startRender();
	void onRenderFinished(MapeRenderResult result);

	QSettings settings_;
	MapePreferences prefs_;
	MapeEngine engine_;

	MapeDiskView *diskView_ = nullptr;
	MapeCodeEditor *codeEditor_ = nullptr;
	MapeMatTexView *matTexView_ = nullptr;
	MapePreviewWidget *previewWidget_ = nullptr;

	QAction *undoAction_ = nullptr;
	QAction *redoAction_ = nullptr;

	QString currentFilePath_;
	QString lastDirectory_;

	std::thread renderThread_;
	bool rendering_ = false;
	bool rerenderPending_ = false;
	bool suppressRender_ = false;
	bool fileIsLatin1_ = false;
};

#endif // INC_MAPE_WINDOW_H
