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

#include "C4Include.h"
#include "c4group/C4Group.h"
#include "mape/MapeWindow.h"
#include "mape/MapeCodeEditor.h"
#include "mape/MapeDiskView.h"
#include "mape/MapeMatTexView.h"
#include "mape/MapePreviewWidget.h"

#include <QAction>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPointer>
#include <QSplitter>
#include <QStatusBar>
#include <QStringDecoder>
#include <QStyle>
#include <QToolBar>
#include <QVBoxLayout>

namespace
{
	const QString kFileFilter = QStringLiteral(
		"Dynamic Map Descriptions (Landscape.txt landscape.txt Map.c map.c);;All Files (*)");

	MapeMapType DetectMapType(const QString &filepath)
	{
		if (filepath.isEmpty())
			return MapeMapType::MapC;
		const QString base = QFileInfo(filepath).fileName();
		if (base.compare(QStringLiteral("Landscape.txt"), Qt::CaseInsensitive) == 0)
			return MapeMapType::LandscapeTxt;
		return MapeMapType::MapC;
	}
} // namespace

MapeWindow::MapeWindow(const QStringList &args, QWidget *parent)
	: QMainWindow(parent),
	  settings_(QStringLiteral("OpenClonk"), QStringLiteral("Mape"))
{
	prefs_.load(settings_);

	QString materialPath = settings_.value(QStringLiteral("material_path")).toString();
	QString landscapePath;

	for (int i = 1; i < args.size(); ++i)
	{
		const QFileInfo fi(args[i]);
		const QString absPath = fi.absoluteFilePath();
		if (fi.fileName().compare(QStringLiteral("Material.ocg"), Qt::CaseInsensitive) == 0)
		{
			materialPath = absPath;
			settings_.setValue(QStringLiteral("material_path"), materialPath);
		}
		else
		{
			landscapePath = absPath;
		}
	}

	auto *central = new QWidget(this);
	auto *rootLayout = new QVBoxLayout(central);
	rootLayout->setContentsMargins(4, 4, 4, 4);
	rootLayout->setSpacing(4);

	diskView_ = new MapeDiskView(central);
	codeEditor_ = new MapeCodeEditor(central);
	matTexView_ = new MapeMatTexView(central);
	previewWidget_ = new MapePreviewWidget(central);

	auto *midSplitter = new QSplitter(Qt::Horizontal, central);
	midSplitter->addWidget(diskView_);
	midSplitter->addWidget(codeEditor_);
	midSplitter->setStretchFactor(0, 0);
	midSplitter->setStretchFactor(1, 1);
	midSplitter->setSizes({200, 600});

	auto *bottomLayout = new QHBoxLayout();
	bottomLayout->setSpacing(5);
	bottomLayout->addWidget(matTexView_, 1);
	bottomLayout->addWidget(previewWidget_, 0, Qt::AlignBottom);

	rootLayout->addWidget(midSplitter, 1);
	rootLayout->addLayout(bottomLayout, 0);
	setCentralWidget(central);

	setupMenusAndToolbar();
	statusBar()->showMessage(tr("Ready"));

	connect(diskView_, &MapeDiskView::materialGroupActivated, this, &MapeWindow::onMaterialGroupActivated);
	connect(diskView_, &MapeDiskView::errorOccurred, this, &MapeWindow::onDiskViewError);
	connect(codeEditor_, &QPlainTextEdit::textChanged, this, &MapeWindow::scheduleRender);
	connect(codeEditor_, &QPlainTextEdit::undoAvailable, undoAction_, &QAction::setEnabled);
	connect(codeEditor_, &QPlainTextEdit::redoAvailable, redoAction_, &QAction::setEnabled);
	connect(codeEditor_->document(), &QTextDocument::modificationChanged, this, &MapeWindow::updateWindowTitle);
	connect(previewWidget_, &MapePreviewWidget::clicked, this, &MapeWindow::scheduleRender);

	setWindowIcon(QIcon(QStringLiteral(":/mape/ocs.ico")));
	resize(800, 600);
	applyPreferences();
	fileIsLatin1_ = false;
	setCurrentFilePath(QString());
	codeEditor_->setFocus();

	if (!materialPath.isEmpty())
	{
		diskView_->extendToPath(materialPath);
	}
	else
	{
		diskView_->extendToPath(QDir::currentPath());
	}

	if (!landscapePath.isEmpty())
	{
		openFile(landscapePath);
	}
}

MapeWindow::~MapeWindow()
{
	if (renderThread_.joinable())
		renderThread_.join();
}

void MapeWindow::setupMenusAndToolbar()
{
	auto *fileMenu = menuBar()->addMenu(tr("&File"));
	auto *editMenu = menuBar()->addMenu(tr("&Edit"));
	auto *helpMenu = menuBar()->addMenu(tr("&Help"));

	auto *toolbar = addToolBar(tr("Main"));
	toolbar->setMovable(false);
	toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);

	auto *newAct = fileMenu->addAction(style()->standardIcon(QStyle::SP_FileIcon), tr("&New"), QKeySequence::New, this, &MapeWindow::onFileNew);
	auto *openAct = fileMenu->addAction(style()->standardIcon(QStyle::SP_DialogOpenButton), tr("&Open..."), QKeySequence::Open, this, &MapeWindow::onFileOpen);
	auto *saveAct = fileMenu->addAction(style()->standardIcon(QStyle::SP_DialogSaveButton), tr("&Save"), QKeySequence::Save, this, &MapeWindow::onFileSave);
	auto *saveAsAct = fileMenu->addAction(style()->standardIcon(QStyle::SP_DriveFDIcon), tr("Save &As..."), QKeySequence::SaveAs, this, &MapeWindow::onFileSaveAs);
	fileMenu->addSeparator();
	fileMenu->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

	undoAction_ = editMenu->addAction(style()->standardIcon(QStyle::SP_ArrowBack), tr("&Undo"), QKeySequence::Undo, codeEditor_, &QPlainTextEdit::undo);
	redoAction_ = editMenu->addAction(style()->standardIcon(QStyle::SP_ArrowForward), tr("&Redo"), QKeySequence::Redo, codeEditor_, &QPlainTextEdit::redo);
	undoAction_->setEnabled(false);
	redoAction_->setEnabled(false);
	editMenu->addSeparator();
	editMenu->addAction(tr("Pr&eferences..."), this, &MapeWindow::onEditPreferences);

	helpMenu->addAction(tr("&About Mape"), this, &MapeWindow::onHelpAbout);

	toolbar->addAction(newAct);
	toolbar->addAction(openAct);
	toolbar->addAction(saveAct);
	toolbar->addAction(saveAsAct);
	toolbar->addSeparator();
	toolbar->addAction(undoAction_);
	toolbar->addAction(redoAction_);
}

void MapeWindow::applyPreferences()
{
	codeEditor_->applyPreferences(prefs_);
	previewWidget_->applyPreferences(prefs_);
	scheduleRender();
}

void MapeWindow::setCurrentFilePath(const QString &filepath)
{
	currentFilePath_ = filepath;
	codeEditor_->setMapType(DetectMapType(filepath));
	updateWindowTitle();
}

void MapeWindow::updateWindowTitle()
{
	const QString modified = codeEditor_->document()->isModified() ? QStringLiteral("*") : QString();
	if (currentFilePath_.isEmpty())
		setWindowTitle(QStringLiteral("%1Mape").arg(modified));
	else
		setWindowTitle(QStringLiteral("%1%2 - Mape").arg(modified, currentFilePath_));
}

bool MapeWindow::confirmClose()
{
	if (!codeEditor_->document()->isModified())
		return true;

	const auto answer = QMessageBox::warning(
		this,
		tr("Unsaved Changes"),
		tr("Save changes to the document before closing?\nUnsaved changes will be permanently lost."),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
		QMessageBox::Save);

	if (answer == QMessageBox::Cancel)
		return false;
	if (answer == QMessageBox::Save)
	{
		onFileSave();
		return !codeEditor_->document()->isModified();
	}
	return true;
}

bool MapeWindow::openFile(const QString &filepath)
{
	QFile file(filepath);
	if (!file.open(QIODevice::ReadOnly))
	{
		QMessageBox::critical(this, tr("Open Error"),
			tr("Could not open '%1': %2").arg(filepath, file.errorString()));
		return false;
	}

	const QByteArray raw = file.readAll();
	QStringDecoder utf8Decoder(QStringDecoder::Utf8);
	QString text = utf8Decoder.decode(raw);
	fileIsLatin1_ = utf8Decoder.hasError();
	if (fileIsLatin1_)
	{
		text = QString::fromLatin1(raw);
	}

	setCurrentFilePath(filepath);
	lastDirectory_ = QFileInfo(filepath).absolutePath();

	suppressRender_ = true;
	codeEditor_->setPlainText(text);
	codeEditor_->document()->setModified(false);
	suppressRender_ = false;

	updateWindowTitle();
	scheduleRender();
	return true;
}

bool MapeWindow::saveFile(const QString &filepath)
{
	QFile file(filepath);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		QMessageBox::critical(this, tr("Save Error"),
			tr("Could not save '%1': %2").arg(filepath, file.errorString()));
		return false;
	}

	const QByteArray data = fileIsLatin1_
		? codeEditor_->toPlainText().toLatin1()
		: codeEditor_->toPlainText().toUtf8();
	if (file.write(data) != data.size())
	{
		QMessageBox::critical(this, tr("Save Error"),
			tr("Failed to write all data to '%1': %2").arg(filepath, file.errorString()));
		return false;
	}

	setCurrentFilePath(filepath);
	lastDirectory_ = QFileInfo(filepath).absolutePath();
	codeEditor_->document()->setModified(false);
	updateWindowTitle();
	return true;
}

void MapeWindow::closeEvent(QCloseEvent *event)
{
	if (confirmClose())
		event->accept();
	else
		event->ignore();
}

void MapeWindow::onFileNew()
{
	if (!confirmClose())
		return;

	fileIsLatin1_ = false;
	setCurrentFilePath(QString());
	codeEditor_->clear();
	codeEditor_->document()->setModified(false);
	updateWindowTitle();
}

void MapeWindow::onFileOpen()
{
	if (!confirmClose())
		return;

	const QString startDir = !lastDirectory_.isEmpty() ? lastDirectory_ : QDir::currentPath();
	const QString filepath = QFileDialog::getOpenFileName(this, tr("Open landscape file..."), startDir, kFileFilter);
	if (!filepath.isEmpty())
		openFile(filepath);
}

void MapeWindow::onFileSave()
{
	if (currentFilePath_.isEmpty())
		onFileSaveAs();
	else
		saveFile(currentFilePath_);
}

void MapeWindow::onFileSaveAs()
{
	const QString startPath = !currentFilePath_.isEmpty()
		? currentFilePath_
		: (!lastDirectory_.isEmpty() ? lastDirectory_ : QDir::currentPath());
	const QString filepath = QFileDialog::getSaveFileName(this, tr("Save landscape file..."), startPath, kFileFilter);
	if (!filepath.isEmpty())
		saveFile(filepath);
}

void MapeWindow::onEditPreferences()
{
	MapePreferencesDialog dialog(prefs_, this);
	if (dialog.exec() == QDialog::Accepted)
	{
		prefs_ = dialog.preferences();
		prefs_.save(settings_);
		applyPreferences();
	}
}

void MapeWindow::onHelpAbout()
{
	QMessageBox::about(
		this,
		tr("About Mape"),
		tr("<h3>Mape %1</h3>"
		   "<p>OpenClonk Landscape.txt &amp; Map.c editor (Qt6).</p>"
		   "<p>Copyright &copy; 2005-2013 Armin Burgmeier<br>"
		   "Copyright &copy; The OpenClonk Team and contributors</p>"
		   "<p>Distributed under the terms of the ISC license.</p>")
			.arg(MapeEngine::engineVersion()));
}

void MapeWindow::onMaterialGroupActivated(C4Group *materialGroup, C4Group *overloadGroup, C4Group *rootGroup, const QString &materialPath)
{
	if (!materialGroup)
		return;

	QString err;
	if (!engine_.loadMaterials(*materialGroup, overloadGroup, rootGroup, &err))
	{
		matTexView_->updateFromEngine(engine_);
		QMessageBox::critical(this, tr("Material Load Error"), err);
		return;
	}

	settings_.setValue(QStringLiteral("material_path"), materialPath);
	matTexView_->updateFromEngine(engine_);
	scheduleRender();
}

void MapeWindow::onDiskViewError(const QString &message)
{
	QMessageBox::critical(this, tr("Disk Browser Error"), message);
}

void MapeWindow::scheduleRender()
{
	if (suppressRender_)
		return;
	if (rendering_)
	{
		rerenderPending_ = true;
		return;
	}
	startRender();
}

void MapeWindow::startRender()
{
	if (renderThread_.joinable())
		renderThread_.join();

	MapeRenderRequest req;
	req.source = codeEditor_->toPlainText();
	req.type = codeEditor_->mapType();
	if (!currentFilePath_.isEmpty())
	{
		const QFileInfo fi(currentFilePath_);
		req.filename = fi.fileName();
		req.scriptPath = QDir(fi.absolutePath()).filePath(QStringLiteral("Script.c"));
	}
	else
	{
		req.filename = (req.type == MapeMapType::LandscapeTxt)
			? QStringLiteral("Landscape.txt")
			: QStringLiteral("Map.c");
	}
	req.width = prefs_.mapWidth;
	req.height = prefs_.mapHeight;
	req.zoom = prefs_.mapZoom;
	req.fixedSeed = prefs_.fixedSeed;
	req.seed = prefs_.randomSeed;

	rendering_ = true;
	rerenderPending_ = false;

	QPointer<MapeWindow> self(this);
	renderThread_ = std::thread([this, self, req = std::move(req)]() mutable {
		MapeRenderResult res = engine_.renderMap(req);
		QMetaObject::invokeMethod(
			qApp,
			[self, res = std::move(res)]() mutable {
				if (self)
					self->onRenderFinished(std::move(res));
			},
			Qt::QueuedConnection);
	});
}

void MapeWindow::onRenderFinished(MapeRenderResult result)
{
	if (renderThread_.joinable())
		renderThread_.join();
	rendering_ = false;

	if (!result.error.isEmpty())
	{
		statusBar()->showMessage(result.error);
		previewWidget_->setImage(QImage());
	}
	else
	{
		statusBar()->showMessage(
			tr("Landscape rendered successfully (%1s)")
				.arg(QString::number(result.elapsedSeconds, 'f', 2)));
		previewWidget_->setImage(result.image);
	}

	if (rerenderPending_)
		startRender();
}
