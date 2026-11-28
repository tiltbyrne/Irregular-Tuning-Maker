#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QSettings>
#include <QFileDialog>
#include <QDockWidget>
#include <QMessageBox>
#include <QSpinBox>
#include <QClipboard>
#include <QThread>
#include <QToolTip>
#include <QScrollBar>
#include <QLineEdit>
#include <QApplication>
#include <QDir>
#include <QCheckBox>

#include <cmath>

#include "weights.h"
#include "settings.h"
#include "dbManager.h"
#include "utilities.h"
#include "customheaderview.h"
#include "scale.h"
#include "scalespacedelegate.h"
#include "scalafilewriter.h"

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , weightFunctions(populateWeightFunctionsMap())
    //if this object is constructed after dbManager::initialise() is called in main.cpp then I think it's impossible for this to return null
    , scaleSpace(settings::scaleSpaceName, dbManager::openDatabase(settings::scaleSpaceName)->loadPattern(), this)
    , currentFileUrl(QUrl::fromLocalFile(dbUtils::makeUrlString(settings::scaleSpaceName, dbUtils::databaseDirectory())))
    , model(new ScaleSpaceModel(&scaleSpace, this))
    , displayModeGroup(new QButtonGroup(this))
    , sizeWeightModeGroup(new QButtonGroup(this))
{
    ui->setupUi(this);
    initialiseWindow();

    initialiseDisplaySettings();
    initialiseMakeCancelButtons();
    initialiseSizeWeightRatioGroup();
    initialisePrecisionSpinBox();
    initialiseScaleSpacesCombo();
    initialiseRangeSpinBox();
    initialiseWeightFunctionsCombo();
    initialiseCutoffDial();
    initialiseAttenuationSlider();
    initialiseSaveSubScaleButtons();
    initialiseSaveScalaFileButtons();
    initialiseSelectionBox();
    initialiseTable();
}

MainWindow::~MainWindow()
{
    tuneScaleCancelRequested = true;

    tuning.waitForFinished();

    delete ui;
}

void MainWindow::changeScaleSpace(const QString &newFile)
{
    const auto newUrl{ QUrl::fromLocalFile(newFile) };
    const auto newDatabase{ dbManager::openDatabase(newUrl) };
    const QFileInfo info{ newFile };

    emit currentUrlChanged(newUrl);
    changeDatabase(info.baseName(), newDatabase);

    const auto blocker{ QSignalBlocker(ui->scaleSpaceCombo) };

    const auto fileInDatabaseDirectory{ dbUtils::isFileInDatabaseDirectory(newUrl) };

    ui->scaleSpaceCombo->setCurrentText(fileInDatabaseDirectory ? info.baseName()
                                                                : settings::customScaleSpaceName);
}

void MainWindow::handleScaleSpaceActivated(QString selection)
{
    if (selection == scaleSpace.getName() &&
        selection != settings::customScaleSpaceName) //opened the same scale space
    {
        if (tableDelegate()->getLastSelectedIndex()) //reselct selection
            postModelResetSelect(tableDelegate()->getLastSelectedIndex().value(), std::nullopt);

        return;
    }

    if (selection == settings::customScaleSpaceName) //opening a custom scale space
    {
        const QFileInfo file{ QFileDialog::getOpenFileName(this,
                                                           "Open File",
                                                           QDir::currentPath(),
                                                           "Scale Space (*." + dbUtils::filetypeName + ")") };

        if (file.exists()) //file found
        {
            const auto newDatabase{ dbManager::openDatabase(file.baseName(), file.absolutePath()) };

            const auto currentInfo{ currentFileUrl.toLocalFile() };

            if (currentInfo != file.filePath()) //file really is new
                emit currentUrlChanged(QUrl::fromLocalFile(file.filePath()));

            changeDatabase(file.baseName(), newDatabase);

            return;
        }
    }
    else //open a built-in scale space
    {
        const auto newDatabase{ dbManager::openDatabase(selection) };

        const auto currentInfo{ currentFileUrl.toLocalFile() };

        const auto file{ QFileInfo(dbUtils::makeUrlString(selection, dbUtils::databaseDirectory())) };

        if (currentInfo != file.filePath()) //file really is new
            emit currentUrlChanged(QUrl::fromLocalFile(file.filePath()));

        changeDatabase(selection, newDatabase);

        return;
    }

    if (selection != settings::customScaleSpaceName) // setting selection combo box
        ui->scaleSpaceCombo->setCurrentIndex(ui->scaleSpaceCombo->findText(scaleSpace.getName()));
}

void MainWindow::initialiseTable()
{
    // table setup --------------------------------------------------------------------------------
    ui->scaleSpaceTable->setModel(model);
    ui->scaleSpaceTable->installEventFilter(this);
    ui->scaleSpaceTable->setItemDelegate(new ScaleSpaceDelegate(&scaleSpace, ui->scaleSpaceTable));
    ui->scaleSpaceTable->setMouseTracking(true);

    ui->scaleSpaceTable->viewport()->setMouseTracking(true);

    auto* horizontalHeader{ new CustomHeaderView(Qt::Horizontal, ui->scaleSpaceTable) };

    ui->scaleSpaceTable->setHorizontalHeader(horizontalHeader);
    ui->scaleSpaceTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->scaleSpaceTable->horizontalHeader()->setMinimumSectionSize(40);

    auto* verticalHeader{ new CustomHeaderView(Qt::Vertical, ui->scaleSpaceTable) };

    ui->scaleSpaceTable->setVerticalHeader(verticalHeader);
    ui->scaleSpaceTable->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->scaleSpaceTable->verticalHeader()->setMinimumSectionSize(20);

    ui->scaleSpaceTable->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->scaleSpaceTable->setFocusPolicy(Qt::StrongFocus);
    ui->scaleSpaceTable->setFocus();

    connect(&scaleSpace,
            &ScaleSpace::spaceTooSmall,
            horizontalHeader,
            [horizontalHeader](auto isTooSmall)
            {
                horizontalHeader->enableAction("delNote", !isTooSmall);
            });
    // --------------------------------------------------------------------------------------------

    // header setup--------------------------------------------------------------------------------
    connect(horizontalHeader,
            &CustomHeaderView::leftClicked,
            this,
            &MainWindow::handleHeaderLeftClicked);

    connect(horizontalHeader,
            &CustomHeaderView::addNote,
            this,
            &MainWindow::handleAddNote);

    connect(horizontalHeader,
            &CustomHeaderView::deleteNote,
            this,
            &MainWindow::handleDeleteNote);

    connect(horizontalHeader,
            &CustomHeaderView::selectNote,
            this,
            [this](const int& note)
            {
                const auto doAction{selectedNotes.end() == std::find(selectedNotes.begin(), selectedNotes.end(), note)};

                selectNotes({note}, doAction);
            });

    connect(horizontalHeader,
            &CustomHeaderView::fillSelection,
            this,
            &MainWindow::handleFillSelection);

    connect(horizontalHeader,
            &CustomHeaderView::clearSelection,
            this,
            &MainWindow::handleClearSelection);

    connect(horizontalHeader,
            &CustomHeaderView::fixNote,
            this,
            [this, horizontalHeader](const int& note)
            {
                const auto fixedNotes{model->getFixedNotes()};
                const auto doAction{fixedNotes.end() == std::find(fixedNotes.begin(), fixedNotes.end(), note)};

                fixNotes({note}, doAction);
            });

    connect(horizontalHeader,
            &CustomHeaderView::fillFixed,
            this,
            &MainWindow::handleFixAll);

    connect(horizontalHeader,
            &CustomHeaderView::clearFixed,
            this,
            &MainWindow::handleUnfixAll);

    connect(verticalHeader,
            &CustomHeaderView::leftClicked,
            this,
            &MainWindow::handleHeaderLeftClicked);

    connect(verticalHeader,
            &CustomHeaderView::addNote,
            this,
            &MainWindow::handleAddNote);

    connect(verticalHeader,
            &CustomHeaderView::deleteNote,
            this,
            &MainWindow::handleDeleteNote);

    connect(verticalHeader,
            &CustomHeaderView::selectNote,
            this,
            [this](const int& note)
            {
                const auto doAction{selectedNotes.end() == std::find(selectedNotes.begin(), selectedNotes.end(), note)};

                selectNotes({note}, doAction);
            });

    connect(verticalHeader,
            &CustomHeaderView::fillSelection,
            this,
            &MainWindow::handleFillSelection);

    connect(verticalHeader,
            &CustomHeaderView::clearSelection,
            this,
            &MainWindow::handleClearSelection);

    connect(verticalHeader,
            &CustomHeaderView::fixNote,
            this,
            [this](const int& note)
            {
                const auto fixedNotes{model->getFixedNotes()};
                const auto doAction{fixedNotes.end() == std::find(fixedNotes.begin(), fixedNotes.end(), note)};

                fixNotes({note}, doAction);
            });

    connect(verticalHeader,
            &CustomHeaderView::fillFixed,
            this,
            &MainWindow::handleFixAll);

    connect(verticalHeader,
            &CustomHeaderView::clearFixed,
            this,
            &MainWindow::handleUnfixAll);
}

void MainWindow::initialiseWeightFunctionsCombo()
{
    ui->weightFuncCombo->addItems(settings::weightFunctionNames);
    ui->weightFuncCombo->addItem(settings::customWeightFuncName);

    model->setWeightFunction(weightFunctions[ui->weightFuncCombo->currentIndex()].second);

    connect(ui->weightFuncCombo,
            &QComboBox::currentIndexChanged,
            this,
            &MainWindow::handleWeightFuncChanged);

    connect(model,
            &ScaleSpaceModel::weightModeArbitrary,
            this,
            [this]()
            {
                const auto blocker{ QSignalBlocker(ui->weightFuncCombo) };
                ui->weightFuncCombo->setCurrentText(settings::customWeightFuncName);
            });
}

void MainWindow::initialiseScaleSpacesCombo()
{
    ui->scaleSpaceCombo->addItems(settings::scaleSpaceNames);

    ui->scaleSpaceCombo->setCurrentIndex(ui->scaleSpaceCombo->findText(settings::scaleSpaceName));
    ui->saveButton->setDisabled(true);

    connect(ui->scaleSpaceCombo,
            &QComboBox::textActivated,
            this,
            &MainWindow::handleScaleSpaceActivated);

    connect(this,
            &MainWindow::currentUrlChanged,
            this,
            &MainWindow::handleCurrentUrlChanged);
}

void MainWindow::initialiseCutoffDial()
{
    connect(ui->cutoffDial,
            &QDial::valueChanged,
            this,
            [this](int value)
            {
                const QSignalBlocker sliderBlocker{ui->cutoffSpinBox};
                ui->cutoffSpinBox->setValue(value);

                handleCutoffChanged();
            });

    ui->cutoffSpinBox->setFocusPolicy(Qt::ClickFocus);

    connect(ui->cutoffSpinBox,
            &QDoubleSpinBox::valueChanged,
            this,
            [this](double value)
            {
                const QSignalBlocker sliderBlocker{ui->cutoffDial};
                ui->cutoffDial->setValue(value);

                handleCutoffChanged();
            });
}

void MainWindow::initialiseAttenuationSlider()
{
    model->setAttenuation(settings::attenuationMidpoint);

    connect(ui->attenuationSlider,
            &QDial::valueChanged,
            this,
            [this](int value)
            {
                const QSignalBlocker spinBoxBlocker{ui->attenuationSpinBox};

                handleAttenuationChanged(value);
            });


    ui->attenuationSpinBox->setFocusPolicy(Qt::ClickFocus);

    connect(ui->attenuationSpinBox,
            &QDoubleSpinBox::valueChanged,
            this,
            [this](double value)
            {
                const QSignalBlocker sliderBlocker{ui->attenuationSlider};

                handleAttenuationChanged(attenuationFromSpinBox(value));
            });

    connect(model,
            &ScaleSpaceModel::attenuationChanged,
            this,
            [this]()
            {
                ui->attenuationSlider->setValue(model->getAttenuation());
                ui->attenuationSpinBox->setValue(attenuationToSpinBox(model->getAttenuation()));
            });
}

void MainWindow::initialiseWindow()
{
    QApplication::instance()->installEventFilter(this);
    setWindowIcon(QIcon(":/images/icon.png"));
    setWindowTitle(settings::scaleSpaceName + " - " + globals::appName);

    resize(QGuiApplication::primaryScreen()->availableGeometry().size() * 2. / 3.);
}

void MainWindow::handleHeaderLeftClicked(const int& clickedNote)
{
    //what type of action should we do - Selection or fixation?
    enum class ActionType
    {
        selection = 0,
        fixation = 1,
    };

    const ActionType action{QGuiApplication::keyboardModifiers() & Qt::ShiftModifier
                                ? ActionType::fixation : ActionType::selection};


    //we can't fix/unfix note 0, it is always fixed but the UI cannot make that clear
    if (action == ActionType::fixation && clickedNote == 0)
        return;

    //which notes should we apply the action to - just the clicked or all instances of it within the range?
    const auto notesCount{ model->getRange() };
    const auto baseIndex{ scaleSpace.getBaseNote(clickedNote) };
    const auto scaleSpaceSize{ scaleSpace.storedSize() };

    std::vector<int> subjectNotes;

    if (QGuiApplication::keyboardModifiers() & Qt::ControlModifier)
    {
        subjectNotes.push_back(baseIndex);

        while (subjectNotes.back() + scaleSpaceSize < notesCount)
            subjectNotes.push_back(subjectNotes.back() + scaleSpaceSize);
    }
    else
    {
        subjectNotes.push_back(clickedNote);
    }

    if (action == ActionType::selection)
    {
        const auto doAction{selectedNotes.end() == std::find(selectedNotes.begin(), selectedNotes.end(), clickedNote)};

        selectNotes(subjectNotes, doAction);
    }
    else //if (action == ActionType::fixation)
    {
        const auto fixedNotes{model->getFixedNotes()};
        const auto doAction{fixedNotes.end() == std::find(fixedNotes.begin(), fixedNotes.end(), clickedNote)};

        fixNotes(subjectNotes, doAction);
    }
}

void MainWindow::initialiseSaveSubScaleButtons()
{
    connect(ui->saveAsButton,
            &QPushButton::clicked,
            this,
            &MainWindow::handleSaveSubScaleSpaceAs);

    connect(ui->saveButton,
            &QPushButton::clicked,
            this,
            &MainWindow::handleSaveSubScaleSpace);
}

void MainWindow::initialiseSaveScalaFileButtons()
{
    ui->exportButton->setDisabled(true);

    connect(ui->exportButton,
            &QPushButton::clicked,
            this,
            &MainWindow::saveScalaFile);
}

void MainWindow::saveScalaFile()
{
    QFileDialog dialog(
        this,
        tr("Save Scala Tuning"),
        QDir::homePath(),
        tr("Scala Tuning Files (*.scl)")
        );

    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setDefaultSuffix("scl");

    if (dialog.exec() != QDialog::Accepted)
        return;

    QString fileName = dialog.selectedFiles().value(0);

    // Fall back to the default filename if empty.
    if (fileName.isEmpty())
        fileName = QDir::homePath() + "/" + ui->scaleSpaceCombo->currentText();

    // Ensure .scl extension.
    if (!fileName.endsWith(".scl", Qt::CaseInsensitive))
        fileName += ".scl";

    // Write Scala file.
    QString errorMessage;

    if (!ScalaFileWriter::writeSCL(
            fileName,
            currentTuning,
            "Tuning made in " + globals::appName + " from " + ui->scaleSpaceCombo->currentText() + " with " +
                                                              ui->weightFuncCombo->currentText() + " weighting",
            &errorMessage))
    {
        QMessageBox::critical(
            this,
            tr("Scala Export Failed"),
            tr("Could not save tuning file:\n\n%1")
                .arg(errorMessage)
            );

        return;
    }
}

void MainWindow::initialiseMakeCancelButtons()
{
    ui->cancelButton->setDisabled(true);
    ui->temperamentBox->installEventFilter(this);

    connect(ui->makeButton,
            &QPushButton::clicked,
            this,
            &MainWindow::handleMakeClicked);

    connect(ui->cancelButton,
            &QPushButton::clicked,
            this,
            &MainWindow::handleCancelClicked);

    ui->clearButton->setDisabled(true);

    connect(ui->clearButton,
            &QPushButton::clicked,
            this,
            &MainWindow::handleClearClicked);

    connect(&watcher,
            &QFutureWatcher<std::vector<long double>>::finished,
            this,
            &MainWindow::makingTuningFinished);
}

void MainWindow::handleSaveSubScaleSpaceAs()
{
    if (!ui->saveAsButton->isEnabled())
        return;

    tableDelegate()->setLastSelectedIndex(std::nullopt);

    QFileDialog dialog(this, "Save File", QDir::currentPath());
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilter("Scale Space (*." + dbUtils::filetypeName + ")");
    dialog.setDefaultSuffix(dbUtils::filetypeName);

    if (dialog.exec() != QDialog::Accepted)
        return;

    const auto url{ dialog.selectedUrls().value(0) };
    if (!url.isValid() || url.isEmpty() || !dbManager::createDatabase(url))
        return;

    const auto newDatabase{ dbManager::openDatabase(url) };

    std::vector<int> notes{ notesToSave() };
    newDatabase->savePattern(scaleSpace.makeSubSizePattern(notes));

    const QFileInfo info{ url.toLocalFile() };
    const auto file{ QFileInfo(dbUtils::makeUrlString(info.baseName(), info.absolutePath())) };

    emit currentUrlChanged(QUrl::fromLocalFile(file.filePath()));

    changeDatabase(file.baseName(), newDatabase);

    ui->scaleSpaceCombo->setCurrentIndex(
        ui->scaleSpaceCombo->findText(settings::customScaleSpaceName));
}

void MainWindow::handleMakeClicked()
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        startMaking();

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        startMaking();
    }
}

void MainWindow::startMaking()
{    
    if (tuning.isRunning()) // restarting must cancel future first
    {
        ui->cancelButton->click();
        QMetaObject::invokeMethod(this,
                                  [this]
                                  {
                                      this->startMaking();
                                  },
                                  Qt::QueuedConnection);

        return;
    }

    ui->cancelButton->setEnabled(true);
    ui->clearButton->setDisabled(true);
    ui->exportButton->setDisabled(true);
    ui->makeProgressBar->setValue(0);

    ui->temperamentBox->setPlainText("Making tuning...");

    tuneScaleCancelRequested = false;

    const auto notesToMakeScaleFrom{notesToSave()};
    std::vector<int> fixedIndices;
    const auto fixedNotes{model->getFixedNotes()};

    for (auto index{0}; index != notesToMakeScaleFrom.size(); ++index)
    {
        if (std::find(fixedNotes.begin(), fixedNotes.end(), notesToMakeScaleFrom[index]) != fixedNotes.end())
            fixedIndices.push_back(index);
    }

    const auto cutoff{ makeCutoffValue() };

    const auto shouldBeUnweighted{ui->weightFuncCombo->currentText() == settings::uniformWeightFunctionName &&
                                  fixedNotes.size() == 0};

    // safely make the thread which calculates the tuning
    tuning = QtConcurrent::run([notesToMakeScaleFrom, fixedIndices, cutoff, shouldBeUnweighted, this]()
    {
        Scale scale{ makeSubIntervalsPattern(notesToMakeScaleFrom) };
        scale.setWeightCutoff(cutoff);
        scale.setUnweighted(shouldBeUnweighted);
        scale.setFixedNotes(fixedIndices);

        return scale.tuneScale(tuneScaleCancelRequested,
                               [this](int progress)
                               {
                                   QMetaObject::invokeMethod(this,
                                                             [this, progress]
                                                             {
                                                                ui->makeProgressBar->setValue(progress);
                                                             },
                                                             Qt::QueuedConnection);
                               });
    });

    watcher.setFuture(tuning);
}

void MainWindow::cancelMaking()
{
    if (!tuning.isRunning())
        return;

    tuneScaleCancelRequested = true;

    ui->cancelButton->setDisabled(true);

    displayTuning();
}

void MainWindow::clearTemperamentBox()
{
    if (tuning.isRunning())
        return;

    currentTuning.clear();

    ui->temperamentBox->clear();

    ui->makeProgressBar->setValue(0);

    ui->clearButton->setDisabled(true);

    ui->exportButton->setDisabled(true);
}

void MainWindow::handleCancelClicked()
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        cancelMaking();

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        cancelMaking();
    }

    ui->makeProgressBar->setValue(0);
}

void MainWindow::handleFillSelection()
{
    const auto range{ model->getRange() };
    selectedNotes.resize(range);

    for(auto note{ 0 }; note != range; ++note)
        selectedNotes[note] = note;

    updateSelectionBox();
}

void MainWindow::handleClearSelection()
{
    selectedNotes.clear();
    ui->selectionBox->clear();
}

void MainWindow::handleFixAll()
{
    const auto hasSelection{ui->scaleSpaceTable->selectionModel()->hasSelection()};
    QModelIndex selection;
    std::optional<QModelIndex> oldSelection;

    auto removedLastSelection{false};

    if (hasSelection)
    {
        selection = ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0];

        oldSelection = tableDelegate()->getLastSelectedIndex();

        if (!(oldSelection->row() == 0 || oldSelection->column() == 0))
        {
            tableDelegate()->setLastSelectedIndex(std::nullopt);

            removedLastSelection = true;
        }
    }

    model->fixAllNotes();

    if (hasSelection && !removedLastSelection)
        postModelResetSelect(selection, oldSelection);
}

void MainWindow::handleUnfixAll()
{
    model->setFixedNotes({});
}

void MainWindow::makingTuningFinished()
{
    if (tuneScaleCancelRequested)
        return;

    tableDelegate()->setLastSelectedIndex(std::nullopt);

    ui->makeButton->setEnabled(true);

    ui->cancelButton->setDisabled(true);

    currentTuning = tuning.result();

    displayTuning();
}

void MainWindow::handlePrecisionChanged(const int &range)
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        model->setPrecision(range);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        model->setPrecision(range);
    }
}

void MainWindow::handleSaveSubScaleSpace()
{
    if (!currentFileUrl.isValid() || !ui->saveButton->isEnabled()) // save invokes save as if not pos
    {
        handleSaveSubScaleSpaceAs();
        return;
    }

    tableDelegate()->setLastSelectedIndex(std::nullopt);

    dbManager::openDatabase(currentFileUrl)->savePattern(
        scaleSpace.makeSubSizePattern(notesToSave()));
}

int makeAdjustedRange(const int& currentRange, const int& oldScaleSpaceSize, const int& newScaleSpaceSize)
{
    if (oldScaleSpaceSize == newScaleSpaceSize)
        return currentRange;

    if (currentRange % oldScaleSpaceSize == 1) // special case for if it ends on an octave
        return 1 + (currentRange / oldScaleSpaceSize) * newScaleSpaceSize;

    const auto newRange{ static_cast<float>(currentRange) *
                         static_cast<float>(newScaleSpaceSize) /
                         static_cast<float>(oldScaleSpaceSize) };

    if (newScaleSpaceSize > oldScaleSpaceSize)
    {
        return std::floor(newRange);
    }
    else
    {
        return std::ceil(newRange);
    }
}

IntervalsPattern MainWindow::makeSubIntervalsPattern(std::vector<int> notes) const
{
    if (notes.empty())
    {
        notes.resize(model->getRange());
        std::iota(notes.begin(), notes.end(), 0);
    }

    const auto notesSize{ notes.size() };

    std::sort(notes.begin(), notes.end());

    IntervalsPattern subIntervalsPattern;
    subIntervalsPattern.reserve(notesSize);

    for (auto noteFromIdx{ 0 }; noteFromIdx != notesSize - 1; ++noteFromIdx)
    {
        subIntervalsPattern.push_back(std::vector<Interval>());
        subIntervalsPattern.back().reserve(notesSize - noteFromIdx - 1);

        for (auto noteToIdx{ noteFromIdx + 1 }; noteToIdx != notesSize; ++noteToIdx)
            subIntervalsPattern.back().push_back(model->interval(notes[noteFromIdx], notes[noteToIdx]));
    }

    return subIntervalsPattern;
}

void MainWindow::displayTuning()
{
    ui->temperamentBox->clear();

    if (currentTuning.empty())
        return;

    ui->temperamentBox->appendPlainText("Decimal tuning");

    for (const auto& note : currentTuning)
    {
        auto noteText{ ldtqs(note, settings::precisionMax, false) };

        if (!noteText.contains("."))
            noteText.append(".0");

        ui->temperamentBox->appendPlainText(noteText);
    }

    ui->temperamentBox->appendPlainText("\nCents tuning");

    for (const auto& note : currentTuning)
    {
        auto noteText{ ldtqs(centsFromRatio(note), settings::precisionMax, false) };

        if (!noteText.contains("."))
            noteText.append(".0");

        ui->temperamentBox->appendPlainText(noteText);
    }

    ui->temperamentBox->verticalScrollBar()->setValue(0);
    ui->temperamentBox->moveCursor(QTextCursor::Start);

    ui->clearButton->setEnabled(true);
    ui->exportButton->setEnabled(true);
}

QString MainWindow::makeTooltipText(const QModelIndex &index)
{
    const auto interval{ model->interval(index.row(), index.column()) };

    return { QString("Interval: [%1, %2]").arg(index.row() + 1).arg(index.column() + 1) +
            "\nSize (d): " + ldtqs(interval.getSize(),                 settings::precisionMax, false) +
            "\nSize (c): " + ldtqs(centsFromRatio(interval.getSize()), settings::precisionMax, false) +
            "\nWeight: "   + ldtqs(interval.getWeight(),               settings::precisionMax, true) };
}

void MainWindow::handleClearClicked()
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reslect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        clearTemperamentBox();

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        clearTemperamentBox();
    }
}

void MainWindow::postModelResetSelect(const QModelIndex &index, const std::optional<QModelIndex>& oldIndex)
{
    if (index.row() >= model->getRange() || index.column() >= model->getRange()) // deselect if out of range
    {
        ui->scaleSpaceTable->selectionModel()->select(index, QItemSelectionModel::Deselect);
        tableDelegate()->setLastSelectedIndex(std::nullopt);
        return;
    }

    ui->scaleSpaceTable->setFocus();

    ui->scaleSpaceTable->setCurrentIndex(index);

    ui->scaleSpaceTable->scrollTo(index);

    ui->scaleSpaceTable->selectionModel()->select(index, QItemSelectionModel::Current);

    if (oldIndex.has_value())
        ui->scaleSpaceTable->update(oldIndex.value());
}

void MainWindow::selectNotes(const std::vector<int> &notes, const bool &select)
{
    const auto hasSelection{ui->scaleSpaceTable->selectionModel()->hasSelection()};
    QModelIndex selection;
    std::optional<QModelIndex> oldSelection;

    if (hasSelection)
    {
        selection = ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0];

        oldSelection = tableDelegate()->getLastSelectedIndex();
    }

    if (select)
    {
        for (const auto& note : notes)
            if (std::find(selectedNotes.begin(), selectedNotes.end(), note) == selectedNotes.end())
                selectedNotes.push_back(note);
    }
    else //if (!select)
    {
        for (const auto& note : notes)
        {
            const auto itr{std::remove(selectedNotes.begin(), selectedNotes.end(), note)};
            if (itr != selectedNotes.end())
                selectedNotes.erase(itr, selectedNotes.end());
        }
    }

    std::sort(selectedNotes.begin(), selectedNotes.end());

    updateSelectionBox();

    if (hasSelection)
        postModelResetSelect(selection, oldSelection);
}

void MainWindow::fixNotes(const std::vector<int> &notes, const bool &fix)
{
    auto fixedNotes{model->getFixedNotes()};

    const auto hasSelection{ui->scaleSpaceTable->selectionModel()->hasSelection()};
    QModelIndex selection;
    std::optional<QModelIndex> oldSelection;

    if (hasSelection)
    {
        selection = ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0];

        oldSelection = tableDelegate()->getLastSelectedIndex();
    }

    auto removedLastSelection{false};

    const auto fixedNotesContainsNote{[&fixedNotes](const auto& note)
        {
            return std::find(fixedNotes.begin(), fixedNotes.end(), note) == fixedNotes.end();
        }};

    if (fix)
    {
        for (const auto& note : notes)
        {
            if (fixedNotesContainsNote(note))
                fixedNotes.push_back(note);

            const auto lastSelectedIndex{tableDelegate()->getLastSelectedIndex()};

            if (lastSelectedIndex.has_value() &&
                (lastSelectedIndex->row() == note || lastSelectedIndex->column() == note) &&
                !(lastSelectedIndex->row() == 0 || lastSelectedIndex->column() == 0))
            {
                tableDelegate()->setLastSelectedIndex(std::nullopt);

                removedLastSelection = true;
            }
        }
    }
    else //if (!fix)
    {
        for (const auto& note : notes)
        {
            const auto itr{ std::remove(fixedNotes.begin(), fixedNotes.end(), note) };
            if (itr != fixedNotes.end())
                fixedNotes.erase(itr, fixedNotes.end());
        }
    }

    model->setFixedNotes(fixedNotes);

    if (hasSelection && !removedLastSelection)
        postModelResetSelect(selection, oldSelection);
}

ScaleSpaceDelegate* MainWindow::tableDelegate() const
{
    return dynamic_cast<ScaleSpaceDelegate*>(ui->scaleSpaceTable->itemDelegate());
}

void MainWindow::updateSelectionBox()
{
    ui->selectionBox->clear();

    if (!selectedNotes.empty())
    {
        QStringList list;

        for (const auto& note : selectedNotes)
            list << QString::number(note + 1);

        QString output{ "Selection: " };
        output.append(list.join(", "));

        ui->selectionBox->appendPlainText(output);
    }
}

std::vector<int> MainWindow::notesToSave() const
{
    auto notesToSave{ selectedNotes };

    if (notesToSave.empty()) // save all if selected notes is empty
    {
        const auto range{ model->getRange() };
        notesToSave.reserve(range);

        for (auto note{ 0 }; note != range; ++note)
            notesToSave.push_back(note);
    }

    return notesToSave;
}

void MainWindow::resetSelection()
{
    tableDelegate()->setLastSelectedIndex(std::nullopt);

    ui->scaleSpaceTable->selectionModel()->clearSelection();
    ui->scaleSpaceTable->setCurrentIndex({});
}

bool MainWindow::handlePasteAmbiguity(std::vector<std::pair<Input, Input>> ambiguousInput)
{
    enum class Choice
    {
        Ascending,
        Descending,
        Skip
    };

    std::vector<Choice> choices;

    choices.reserve(ambiguousInput.size());

    QDialog dialog;

    dialog.setWindowTitle("Interval Input Ambiguity");

    const auto layout{ new QVBoxLayout(&dialog) };
    layout->setDirection(QBoxLayout::TopToBottom);

    const auto instruction{ new QLabel(&dialog) };

    layout->addWidget(instruction);

    layout->addSpacing(QFontMetrics(instruction->font()).height());

    const auto detailsAscendingTypeText{ new QLabel(&dialog) };
    detailsAscendingTypeText->setText("Ascending:");
    detailsAscendingTypeText->setAlignment(Qt::AlignRight | Qt::AlignTop);
    detailsAscendingTypeText->setWordWrap(false);

    const auto detailsAscedingValueText{ new QLabel(&dialog) };
    detailsAscedingValueText->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    detailsAscedingValueText->setWordWrap(true);

    const auto detailsDescendingTypeText{ new QLabel(&dialog) };
    detailsDescendingTypeText->setText("Descending:");
    detailsDescendingTypeText->setAlignment(Qt::AlignRight | Qt::AlignTop);
    detailsDescendingTypeText->setWordWrap(false);

    const auto detailsDescendingValueText{ new QLabel(&dialog) };
    detailsDescendingValueText->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    detailsDescendingValueText->setWordWrap(true);

    const auto typeWidth{ QFontMetrics(detailsAscendingTypeText->font())
                              .horizontalAdvance("Descending:") };

    detailsAscendingTypeText->setMinimumWidth(typeWidth);
    detailsDescendingTypeText->setMinimumWidth(typeWidth);

    const auto detailsLayout{ new QGridLayout(&dialog) };

    detailsLayout->addWidget(detailsAscendingTypeText, 0, 0);
    detailsLayout->addWidget(detailsAscedingValueText, 0, 1);

    detailsLayout->addWidget(detailsDescendingTypeText, 1, 0);
    detailsLayout->addWidget(detailsDescendingValueText, 1, 1);

    detailsLayout->setColumnMinimumWidth(0, typeWidth);
    detailsLayout->setColumnStretch(0, 0);
    detailsLayout->setColumnStretch(1, 1);

    layout->addLayout(detailsLayout);

    layout->addSpacing(QFontMetrics(instruction->font()).height());

    // All four buttons on the same line
    const auto buttonLayout{ new QHBoxLayout() };

    const auto ascendingInputButton{ new QPushButton("Ascending", &dialog) },
        descendingInputButton{ new QPushButton("Descending", &dialog) },
        skipButton{ new QPushButton("Skip", &dialog) },
        cancelButton{ new QPushButton("Cancel", &dialog) };

    buttonLayout->addWidget(ascendingInputButton);
    buttonLayout->addWidget(descendingInputButton);
    buttonLayout->addWidget(skipButton);
    buttonLayout->addSpacing(skipButton->sizeHint().width() / 2);
    buttonLayout->addWidget(cancelButton);

    layout->addLayout(buttonLayout);

    // Checkbox and counter at the bottom, on their own line
    const auto applyToAllCheckBox{ new QCheckBox("Apply this choice to all remaining intervals", &dialog) };

    layout->addWidget(applyToAllCheckBox);

    //store selected choice
    std::optional<Choice> selectedChoice;

    //connect choice buttons
    QObject::connect(ascendingInputButton, &QPushButton::clicked,
                     &dialog, [&]()
                     {
                         selectedChoice = Choice::Ascending;
                         dialog.accept();
                     });

    QObject::connect(descendingInputButton, &QPushButton::clicked,
                     &dialog, [&]()
                     {
                         selectedChoice = Choice::Descending;
                         dialog.accept();
                     });

    QObject::connect(skipButton, &QPushButton::clicked,
                     &dialog, [&]()
                     {
                         selectedChoice = Choice::Skip;
                         dialog.accept();
                     });

    QObject::connect(cancelButton, &QPushButton::clicked,
                     &dialog, &QDialog::reject);

    const QString mode{ model->getIntervalMode() == IntervalMode::size ? "size" : "weight" };

    for (auto i{ 0 }; i < ambiguousInput.size(); ++i)
    {
        const auto input{ ambiguousInput[i] };

        // Update the description for the current index
        instruction->setText(QString("<b>Select which inversion's ") + mode +
                             QString(" to directly input to (%1/%2)<b>").arg(static_cast<qulonglong>(i + 1)).arg(ambiguousInput.size()));

        detailsAscedingValueText->setText("input '" + input.first.value + "' to the " + mode +
                                          QString(" of inversion [%1, %2]").arg(input.first.index.row() + 1).arg(input.first.index.column() + 1));

        detailsDescendingValueText->setText("input '" + input.second.value + "' to the " + mode +
                                           QString(" of inversion [%2, %1]").arg(input.first.index.row() + 1).arg(input.first.index.column() + 1));

        selectedChoice.reset();
        applyToAllCheckBox->setChecked(false);

        if (dialog.exec() != QDialog::Accepted)
        {
            choices.clear();
            return false;
        }

        if (!selectedChoice.has_value())
            continue;

        // Record the current choice
        choices.push_back(*selectedChoice);

        // If requested, apply this choice to all remaining indexes
        if (applyToAllCheckBox->isChecked())
        {
            for (auto j{ i + 1}; j < ambiguousInput.size(); ++j)
                choices.push_back(*selectedChoice);

            break;
        }
    }

    for (auto i{ 0 }; i < ambiguousInput.size(); ++i)
    {
        switch(choices[i])
        {
        case Choice::Ascending: model->setData(ambiguousInput[i].first.index, ambiguousInput[i].first.value, Qt::EditRole);
            break;
        case Choice::Descending: model->setData(ambiguousInput[i].second.index, ambiguousInput[i].second.value, Qt::EditRole);
            break;
        case Choice::Skip:
            break;
        default:;
        }
    }

    return true;
}

void MainWindow::handleAddNote(int noteToAdd, bool cameFromAddBefore)
{
    const auto initialSize{ scaleSpace.storedSize() };

    const auto addedNoteIsRepetition{ cameFromAddBefore && noteToAdd % initialSize == 0 };

    auto baseNoteToAdd{ noteToAdd };

    if (addedNoteIsRepetition)
        baseNoteToAdd = 0;

    if (baseNoteToAdd != 0 && baseNoteToAdd % initialSize == 0)
        baseNoteToAdd = initialSize;
    else
        baseNoteToAdd %= initialSize;

    ui->rangeSpinBox->setValue(postAddNoteShift(baseNoteToAdd, model->getRange() - 1, initialSize) + 1);

    scaleSpace.addNote(baseNoteToAdd, {});

    model->reset();

    // keep selection the same
    if (const auto selection{ tableDelegate()->getLastSelectedIndex()})
        postModelResetSelect(model->index(postAddNoteShift(baseNoteToAdd,
                                                           selection.value().row(),
                                                           initialSize),
                                          postAddNoteShift(baseNoteToAdd,
                                                           selection.value().column(),
                                                           initialSize)),
                             selection.value());

    // keep selectedNotes the same
    for (auto& note : selectedNotes)
        note = postAddNoteShift(baseNoteToAdd, note, initialSize);

    updateSelectionBox();

    auto fixedNotes{model->getFixedNotes()};
    for (auto& note : fixedNotes)
        note = postAddNoteShift(baseNoteToAdd, note, initialSize);

    model->setFixedNotes(fixedNotes);
}

void MainWindow::handleDeleteNote(int noteToDelete)
{
    const auto initialSize{ scaleSpace.storedSize() };

    auto baseNoteToDelete{ scaleSpace.getBaseNote(noteToDelete) };

    QModelIndex selection;

    if (ui->scaleSpaceTable->selectionModel()->hasSelection())
        selection = ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0];

    scaleSpace.removeNote(noteToDelete);

    ui->rangeSpinBox->setValue(postRemoveNoteShift(baseNoteToDelete, model->getRange() - 1, initialSize) + 1);

    model->reset();

    // note might be an octave displacement of baseNoteToDelete
    const auto isDeleted{[&baseNoteToDelete, &initialSize](const int& note)
                         {
                             return ((note - baseNoteToDelete) % initialSize) == 0;
                         }};

    // keep selection the same
    if (selection.isValid() && !isDeleted(selection.row()) && !isDeleted(selection.column()))
        postModelResetSelect(model->index(postRemoveNoteShift(baseNoteToDelete,
                                                              selection.row(),
                                                              initialSize),
                                          postRemoveNoteShift(baseNoteToDelete,
                                                              selection.column(),
                                                              initialSize)),
                             selection);
    else
        tableDelegate()->setLastSelectedIndex(std::nullopt);

    const auto prepareSubjectNotes{[&isDeleted, &baseNoteToDelete, &initialSize](std::vector<int>& subjectNotes)
        {
            std::vector<int> notesToDelete;

            for (auto index{ 0 }; index != subjectNotes.size(); ++index)
            {
                if (!isDeleted(subjectNotes[index]))
                    subjectNotes[index] = postRemoveNoteShift(baseNoteToDelete,
                                                              subjectNotes[index],
                                                              initialSize);
                else
                    notesToDelete.push_back(index - notesToDelete.size());
            }

            return notesToDelete;
        }};

    // keep selectedNotes the same
    const auto selectionsToDelete{prepareSubjectNotes(selectedNotes)};

    for (const auto& index : selectionsToDelete)
        selectedNotes.erase(selectedNotes.begin() + index);

    updateSelectionBox();

    // keep fixedNotes the same
    auto fixedNotes{model->getFixedNotes()};

    const auto fixedNotesToDelete{prepareSubjectNotes(fixedNotes)};

    for (const auto& index : fixedNotesToDelete)
        fixedNotes.erase(fixedNotes.begin() + index);

    model->setFixedNotes(fixedNotes);
}

void MainWindow::initialiseRangeSpinBox()
{
    ui->rangeSpinBox->setRange(2, settings::maxTableSize);
    ui->rangeSpinBox->setValue(scaleSpace.size());

    connect(ui->rangeSpinBox,
            &QSpinBox::valueChanged,
            this,
            &MainWindow::handleRangeChanged);
}

void MainWindow::handleRangeChanged(const int& range)
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        model->setRange(range);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        model->setRange(range);
    }

    if (!selectedNotes.empty())
    {
        int newSize{ 0 };

        for (const auto& note : selectedNotes)
        {
            if (note >= range)
                break;

            ++newSize;
        }

        selectedNotes.resize(newSize);

        updateSelectionBox();
    }
}

void MainWindow::handleAttenuationChanged(double attenuation)
{
    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        model->setAttenuation(attenuation);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        model->setAttenuation(attenuation);
    }
}

void MainWindow::handleCutoffChanged()
{
    if (!ui->scaleSpaceTable->selectionModel()->hasSelection()) // don't reselect selection
        return;

    const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

    const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

    postModelResetSelect(selection, oldSelection);
}

void MainWindow::handleWeightFuncChanged(const int &index)
{
    auto setFunc{ [this](int index)
        {
            if (ui->weightFuncCombo->itemText(index) == settings::customWeightFuncName)
            {
                const QSignalBlocker blocker{ model };

                model->setWeightMode(WeightMode::Arbitrary);
            }
            else
                model->setWeightFunction(weightFunctions[index].second);
        } };

    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        setFunc(index);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        setFunc(index);
    }
}

void MainWindow::handleChangeDisplay(const DisplayMode &mode)
{
    displayModeGroup->button(static_cast<int>(mode))->setChecked(true);

    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        model->setDisplayMode(mode);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        model->setDisplayMode(mode);
    }
}

void MainWindow::handleChangeSizeWeight(const IntervalMode &mode)
{
    sizeWeightModeGroup->button(static_cast<int>(mode))->setChecked(true);

    if (ui->scaleSpaceTable->selectionModel()->hasSelection()) // reselect selection
    {
        const auto selection{ ui->scaleSpaceTable->selectionModel()->selectedIndexes()[0] };

        const auto oldSelection{ tableDelegate()->getLastSelectedIndex() };

        model->setIntervalMode(mode);

        postModelResetSelect(selection, oldSelection);
    }
    else
    {
        model->setIntervalMode(mode);
    }
}

void MainWindow::initialiseDisplaySettings()
{
    displayModeGroup->addButton(ui->ratioRadioButton, static_cast<int>(DisplayMode::ratio));
    displayModeGroup->addButton(ui->centsRadioButton, static_cast<int>(DisplayMode::cents));

    displayModeGroup->setExclusive(true);

    ui->ratioRadioButton->setChecked(true);

    connect(displayModeGroup,
            &QButtonGroup::idReleased,
            this,
            [this](int id)
            {
                handleChangeDisplay(static_cast<DisplayMode>(id));
            });
}

void MainWindow::initialiseSizeWeightRatioGroup()
{
    sizeWeightModeGroup->addButton(ui->sizeRadioButton, static_cast<int>(IntervalMode::size));
    sizeWeightModeGroup->addButton(ui->weightRadioButton, static_cast<int>(IntervalMode::weight));

    sizeWeightModeGroup->setExclusive(true);

    ui->sizeRadioButton->setChecked(true);
    model->setIntervalMode(IntervalMode::size);

    connect(sizeWeightModeGroup,
            &QButtonGroup::idReleased,
            this,
            [this](int id)
            {
                handleChangeSizeWeight(static_cast<IntervalMode>(id));
            });
}

void MainWindow::initialisePrecisionSpinBox()
{
    ui->precisionSpinBox->setRange(1, settings::precisionMax);

    ui->precisionSpinBox->setValue(settings::precision);
    model->setPrecision(settings::precision);

    connect(ui->precisionSpinBox,
            &QSpinBox::valueChanged,
            this,
            &MainWindow::handlePrecisionChanged);
}

void MainWindow::initialiseSelectionBox()
{
    const auto& selectionBox{ ui->selectionBox };
    selectionBox->setFixedHeight(selectionBox->fontMetrics().height() +
                                 2 * selectionBox->contentsMargins().top() + 8);

    selectionBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void MainWindow::handleCurrentUrlChanged(QUrl newUrl)
{
    currentFileUrl = newUrl;

    QFileInfo info{ newUrl.toLocalFile() };

    ui->saveButton->setEnabled(!dbUtils::isFileInDatabaseDirectory(newUrl));
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    auto *keyEvent{ static_cast<QKeyEvent*>(event) };

    if (event->type() == QEvent::KeyPress)
    {
        if (obj == ui->scaleSpaceTable)
        {
            auto idx{ ui->scaleSpaceTable->currentIndex() };

            if (!idx.isValid())
                return QObject::eventFilter(obj, event);

            if (keyEvent->matches(QKeySequence::Copy))
            {
                QGuiApplication::clipboard()->setText(ldtqs(model->currentValue(idx.row(), idx.column())));

                return true;
            }
            if (keyEvent->matches(QKeySequence::Paste))
            {
                const auto text{ QGuiApplication::clipboard()->text() };

                auto rows{ text.split(QRegularExpression("\r?\n")) };

                std::vector<Input> encounteredInput;
                std::vector<std::pair<Input, Input>> ambiguousInput;

                const auto shouldCancel{ [this](const int& size)
                    {
                        return model->getIntervalMode() == IntervalMode::size && //we cancel if we cross the period displacement
                           (size > scaleSpace.storedSize() &&
                            model->getRange() > scaleSpace.storedSize());
                    }};

                const auto cancelPasteWarning{ [](const QString& message)
                    {
                        QMessageBox::warning(nullptr, "Warning", message, QMessageBox::Ok);
                    }};

                const QString periodDisplacementMessage{ "Period-displaced intervals cannot simultaniously change size." };

                auto pasteCanceled{ false };

                if (shouldCancel(rows.size() - 1)) // -1 here because excel puts an empty row
                    pasteCanceled = true;

                for (auto row{ 0 }; row < rows.size(); ++row)
                {
                    if (pasteCanceled == true || row + idx.row() >= model->getRange())
                        break;

                    const auto columns{ rows[row].split('\t') };

                    if (shouldCancel(columns.size()))
                        pasteCanceled = true;

                    for (auto column{ 0 }; column < columns.size(); ++column)
                    {
                        if (pasteCanceled == true || column + idx.column() >= model->getRange())
                            break;

                        const Input input{model->index(row + idx.row(), column + idx.column()), columns[column].trimmed()};

                        //pasted index or value is invalid
                        if (input.value.isEmpty() || input.index.row() == input.index.column())
                            continue;

                        //if we already encountered this index then it should be erased from encountered
                        //because it is ambiguous, othwersie it should be added to encountered
                        const auto foundInputItr{
                            std::find_if(encounteredInput.begin(), encounteredInput.end(),
                                         [&input](const auto& itrInput)
                                         {
                                            return (itrInput.index.row() == input.index.column() &&
                                                    itrInput.index.column() == input.index.row());
                                         })};


                        if (foundInputItr != encounteredInput.end())
                        {
                            ambiguousInput.push_back(input.index.row() < input.index.column()
                                                        ? std::make_pair(input, *foundInputItr)
                                                        : std::make_pair(*foundInputItr, input));

                            encounteredInput.erase(foundInputItr);
                        }
                        else
                        {
                            encounteredInput.push_back(input);
                        }
                    }
                }

                if (pasteCanceled)
                {
                    cancelPasteWarning(periodDisplacementMessage);
                }
                else if (handlePasteAmbiguity(ambiguousInput))
                {
                    for (const auto& input : encounteredInput)
                        model->setData(input.index, input.value, Qt::EditRole);
                }

                return true;
            }
            if (keyEvent->key() == Qt::Key_Delete || keyEvent->key() == Qt::Key_Backspace)
            {
                ui->scaleSpaceTable->model()->setData(idx, model->defaultText(), Qt::EditRole);
                return true;
            }
            if (keyEvent->key() == Qt::Key_Left &&
                keyEvent->modifiers() == Qt::ShiftModifier)
            {
                if (idx.column() - scaleSpace.storedSize() >= 0 &&
                    tableDelegate()->getLastSelectedIndex() != std::nullopt)
                    postModelResetSelect(model->index(idx.row(), idx.column() - scaleSpace.storedSize()), idx);

                return true;
            }
            if (keyEvent->key() == Qt::Key_Right &&
                keyEvent->modifiers() == Qt::ShiftModifier)
            {
                if (idx.column() + scaleSpace.storedSize() < model->getRange() &&
                    tableDelegate()->getLastSelectedIndex() != std::nullopt)
                    postModelResetSelect(model->index(idx.row(), idx.column() + scaleSpace.storedSize()), idx);

                return true;
            }
            if (keyEvent->key() == Qt::Key_Up &&
                keyEvent->modifiers() == Qt::ShiftModifier)
            {
                if (idx.row() - scaleSpace.storedSize() >= 0 &&
                    tableDelegate()->getLastSelectedIndex() != std::nullopt)
                    postModelResetSelect(model->index(idx.row() - scaleSpace.storedSize(), idx.column()), idx);

                return true;
            }
            if (keyEvent->key() == Qt::Key_Down &&
                keyEvent->modifiers() == Qt::ShiftModifier)
            {
                if (idx.row() + scaleSpace.storedSize() < model->getRange() &&
                    tableDelegate()->getLastSelectedIndex() != std::nullopt)
                    postModelResetSelect(model->index(idx.row() + scaleSpace.storedSize(), idx.column()), idx);

                return true;
            }
        }

        if (keyEvent->key() == Qt::Key_Tab)
        {
            swapDisplayMode();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Space)
        {
            swapIntervalMode();
            return true;
        }
        if (keyEvent->matches(QKeySequence::Save))
        {
            handleSaveSubScaleSpace();
            return true;
        }
        if (keyEvent->matches(QKeySequence::SaveAs))
        {
            handleSaveSubScaleSpaceAs();
            return true;
        }
        if (keyEvent->matches(QKeySequence::Open))
        {
            emit ui->scaleSpaceCombo->textActivated(settings::customScaleSpaceName);
            return true;
        }
        if ((keyEvent->key() == Qt::Key_Return ||
             keyEvent->key() == Qt::Key_Enter) &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->makeButton->click();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Delete &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->cancelButton->click();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Backspace &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->clearButton->click();
            return true;
        }
        if (keyEvent->key() == Qt::Key_E &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->exportButton->click();
            return true;
        }
        if (keyEvent->key() == Qt::Key_Up &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->cutoffDial->setValue(ui->cutoffDial->value() + 1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Down &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->cutoffDial->setValue(ui->cutoffDial->value() - 1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Left &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->attenuationSlider->setValue(ui->attenuationSlider->value() - 1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Right &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->attenuationSlider->setValue(ui->attenuationSlider->value() + 1);
            return true;
        }
        if ((keyEvent->key() == Qt::Key_Plus &&
             keyEvent->modifiers() == Qt::ControlModifier) ||
            keyEvent->key() == Qt::Key_Equal)
        {
            ui->rangeSpinBox->setValue(ui->rangeSpinBox->value() + 1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Minus &&
            keyEvent->modifiers() == Qt::ControlModifier)
        {
            ui->rangeSpinBox->setValue(ui->rangeSpinBox->value() - 1);
            return true;
        }
        if (keyEvent->key() == Qt::Key_Plus &&
            keyEvent->modifiers() == Qt::ShiftModifier)
        {
            if (model->getRange() <= settings::maxTableSize - scaleSpace.storedSize())
                ui->rangeSpinBox->setValue(ui->rangeSpinBox->value() + scaleSpace.storedSize());

            return true;
        }
        if ((keyEvent->key() == Qt::Key_Minus &&
             keyEvent->modifiers() == Qt::ShiftModifier) ||
            keyEvent->key() == Qt::Key_Underscore)
        {
            if (model->getRange() > scaleSpace.size())
                ui->rangeSpinBox->setValue(ui->rangeSpinBox->value() - scaleSpace.storedSize());

            return true;
        }
        if (keyEvent->key() == Qt::Key_Escape &&
            (tableDelegate()->getLastSelectedIndex() != std::nullopt ||
             ui->scaleSpaceTable->selectionModel()->hasSelection()))
        {
            resetSelection();
            return true;
        }
    }

    if (event->type() == QEvent::ToolTip && obj == ui->scaleSpaceTable->viewport())
    {
        const auto* helpEvent{ static_cast<QHelpEvent*>(event) };

        const auto index{ ui->scaleSpaceTable->indexAt(helpEvent->pos()) };

        if (index.isValid())
            QToolTip::showText(helpEvent->globalPos(), makeTooltipText(index), ui->scaleSpaceTable);

        return true;
    }

    if (event->type() == QEvent::FocusIn && (obj == ui->temperamentBox ||
                                             obj == ui->attenuationSpinBox ||
                                             obj == ui->cutoffSpinBox))
    {
        tableDelegate()->setLastSelectedIndex(std::nullopt);
        ui->scaleSpaceTable->selectionModel()->clearSelection();
        //return true;
    }

    return QObject::eventFilter(obj, event);
}

void MainWindow::changeDatabase(const QString& newName, const std::unique_ptr<dbCurrnet>& newDatabase, const bool& shouldAdjustRange)
{
    if (newDatabase.get() == nullptr)
        return;

    // informing other parts of the application before reseting model
    resetSelection();

    selectedNotes.clear();
    ui->selectionBox->clear();

    model->setFixedNotes({});

    const auto oldSize{ scaleSpace.storedSize() };

    scaleSpace.setScaleSpace(newName, newDatabase->loadPattern());

    if (shouldAdjustRange)
        ui->rangeSpinBox->setValue(makeAdjustedRange(model->getRange(), oldSize, scaleSpace.storedSize()));

    setWindowTitle(newName + " - " + globals::appName);

    // finally, reset the model
    model->reset();
}

void MainWindow::swapIntervalMode()
{
    handleChangeSizeWeight(model->getIntervalMode() == IntervalMode::size ? IntervalMode::weight
                                                                          : IntervalMode::size);
}

void MainWindow::swapDisplayMode()
{
    handleChangeDisplay(model->getDisplayMode() == DisplayMode::ratio ? DisplayMode::cents
                                                                      : DisplayMode::ratio);
}

long double MainWindow::makeCutoffValue() const
{
    const auto size{ notesToSave().size() };

    const auto maximum{ static_cast<long double>(ui->cutoffSpinBox->maximum()) };

    const auto maxTableSize{ static_cast<long double>(settings::maxTableSize) };

    const auto exponent{ settings::cutoffValueCurveExponent *
                         std::pow((maxTableSize - size) / maxTableSize,
                                   settings::cutoffValueCurveExponent) };

    //9.7656249999999994e-04 seems to be the minimum value at which calculation actually happens
    //       (for this ^ many digits, for size = 1024)

    return std::pow((maximum - ui->cutoffSpinBox->value()) / maximum, exponent) / size;
}

int postAddNoteShift(int baseNoteAdded, int originalNote, const int& scaleSpaceSize)
{
    auto adjustedRow{ baseNoteAdded };
    auto shiftedNote{ originalNote };

    while (adjustedRow <= originalNote)
    {
        adjustedRow += scaleSpaceSize;
        ++shiftedNote;
    }

    return shiftedNote;
}

int postRemoveNoteShift(int baseNoteRemoved, const int originalNote, const int &scaleSpaceSize)
{
    auto shiftedNote{ originalNote };
    auto adjustedRow{ baseNoteRemoved };

    while (adjustedRow <= originalNote)
    {
        adjustedRow += scaleSpaceSize;
        --shiftedNote;
    }

    return shiftedNote;
}

void initialisePalette()
{
    QApplication::setStyle("Fusion");

    QPalette pal = qApp->palette();
    pal.setColor(QPalette::Highlight, settings::highlight);
    pal.setColor(QPalette::Accent, settings::highlight);

    qApp->setPalette(pal);
}

double attenuationToSpinBox(const double& attenuation)
{
    return attenuation - settings::attenuationMidpoint;
}

double attenuationFromSpinBox(const double &attenuation)
{
    return attenuation + settings::attenuationMidpoint;
}
