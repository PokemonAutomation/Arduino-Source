/*  String Select
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <QHBoxLayout>
#include <QLabel>
#include <QCompleter>
#include <QLineEdit>
#include "Common/Cpp/PrettyPrint.h"
#include "CommonFramework/Logging/Logger.h"
#include "CommonFramework/ImageTypes/ImageRGB32_Qt.h"
#include "StringSelectWidget.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{


template class RegisterUiStateQtWidget<StringSelectCellWidget>;
template class RegisterUiStateQtWidget<StringSelectOptionWidget>;


//  Shows the selected entry's text in its own color. An entry with no color
//  keeps the theme's text color: Color() is 0, which Qt draws as black.
static void set_selected_text_color(Color color, QLineEdit& line_edit){
    QPalette palette;
    if (color){
        palette.setColor(QPalette::Text, QColor((uint32_t)color));
    }
    line_edit.setPalette(palette);
}




StringSelectCellWidget::~StringSelectCellWidget(){
    m_value.remove_listener(*this);
}
StringSelectCellWidget::StringSelectCellWidget(QWidget& parent, StringSelectCell& value)
    : NoWheelCompactComboBox(&parent)
    , ConfigWidget(value, *this)
    , m_value(value)
{
    this->setEditable(true);
    this->setInsertPolicy(QComboBox::NoInsert);
    this->completer()->setCompletionMode(QCompleter::PopupCompletion);
    this->completer()->setFilterMode(Qt::MatchContains);
    this->setIconSize(QSize(25, 25));
//    this->setFrame(false);

    StringSelectCell::Snapshot current = value.snapshot();
    const StringSelectEntry& entry = (*current.database)[current.index];
    m_loaded_database = current.database;
    QPixmap pixmap = QPixmap::fromImage(to_QImage_ref(entry.icon));
    this->addItem(pixmap, QString::fromStdString(entry.display_name));
    this->setCurrentIndex(0);
//    this->setMinimumContentsLength((int)value.database().longest_text_length());

    StringSelectCellWidget::update_value();

    set_selected_text_color(entry.text_color, *this->lineEdit());

    connect(
        this, static_cast<void(QComboBox::*)(int)>(&QComboBox::activated),
        this, [this](int index){
            if (index < 0){
                m_value.restore_defaults();
                return;
            }
            m_value.set_by_name(this->itemText(index).toStdString());
//            cout << "index = " << index << endl;
        }
    );

    value.add_listener(*this);
}

void StringSelectCellWidget::load_options(){
//    cout << "load_options()" << endl;
    StringSelectCell::Snapshot current = m_value.snapshot();
    const std::vector<StringSelectEntry>& cases = current.database->case_list();
    if (this->count() <= 1 || m_loaded_database != current.database){
        m_loaded_database = current.database;
        global_logger_tagged().log("Loading dropdown with " + tostr_u_commas(cases.size()) + " elements.");
        this->clear();
        for (const StringSelectEntry& item : cases){
            QPixmap pixmap = QPixmap::fromImage(to_QImage_ref(item.icon));
            this->addItem(pixmap, QString::fromStdString(item.display_name));
            if (item.text_color){
                this->setItemData(this->count() - 1, QBrush(QColor((uint32_t)item.text_color)), Qt::ForegroundRole);
            }
        }
    }
    this->setCurrentIndex((int)current.index);

    set_selected_text_color(cases[current.index].text_color, *this->lineEdit());

    update_size_cache();
}
void StringSelectCellWidget::hide_options(){
//    cout << "hide_options()" << endl;
    StringSelectCell::Snapshot current = m_value.snapshot();
    const StringSelectEntry& entry = (*current.database)[current.index];
    do{
        //  The list was replaced.
        if (m_loaded_database != current.database){
            break;
        }

        //  All options shown.
        if (this->count() > 1){
            break;
        }

        //  No valid index.
        int ui_index = this->currentIndex();
        if (ui_index < 0){
            break;
        }

        //  Mismatching selection.
        std::string name = this->itemText(ui_index).toStdString();
        if (name != entry.display_name){
            break;
        }

        return;
    }while (false);

    //  Remove all elements and add the one that is selected.
    m_loaded_database = current.database;
    this->clear();
    QPixmap pixmap = QPixmap::fromImage(to_QImage_ref(entry.icon));
    this->addItem(pixmap, QString::fromStdString(entry.display_name));
    this->setCurrentIndex(0);

    set_selected_text_color(entry.text_color, *this->lineEdit());

}
QSize StringSelectCellWidget::sizeHint() const{
    QSize ret = NoWheelCompactComboBox::sizeHint();
//    cout << ret.width() << " x " << ret.height() << endl;

    double width = ret.width();
    double height = ret.height();

    width *= 1.25;
    height *= 1.25;

    return QSize((int)width, (int)height);
}
void StringSelectCellWidget::focusInEvent(QFocusEvent* event){
//    cout << "focusInEvent()" << endl;
    update_value();
    NoWheelCompactComboBox::focusInEvent(event);
}
void StringSelectCellWidget::focusOutEvent(QFocusEvent* event){
//    cout << "focusOutEvent()" << endl;
    NoWheelCompactComboBox::focusOutEvent(event);
//    update_value();
}
void StringSelectCellWidget::update_value(){
    if (hasFocus()){
        load_options();
    }else{
        hide_options();
    }
}
void StringSelectCellWidget::on_config_value_changed(void* object){
    QMetaObject::invokeMethod(this, [this]{
        update_value();
    }, Qt::QueuedConnection);
}





StringSelectOptionWidget::StringSelectOptionWidget(QWidget& parent, StringSelectOption& value)
    : QWidget(&parent)
    , ConfigWidget(value, *this)
    , m_cell(new StringSelectCellWidget(parent, value))
{
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    QLabel* text = new QLabel(QString::fromStdString(value.label()), this);
    text->setWordWrap(true);
    layout->addWidget(text, 1);
    layout->addWidget(m_cell, 1);
}





}
