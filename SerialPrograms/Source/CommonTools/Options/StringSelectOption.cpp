/*  String Select
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <map>
#include <memory>
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Containers/Pimpl.tpp"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "Common/Cpp/Json/JsonValue.h"
#include "Common/Cpp/Json/JsonArray.h"
#include "StringSelectOption.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{


struct StringSelectDatabase::Data{
    size_t m_longest_text_length = 0;
    std::vector<StringSelectEntry> m_list;
    std::map<std::string, size_t> m_slug_to_entry;
    std::map<std::string, size_t> m_display_name_to_entry;

    size_t search_index_by_slug(const std::string& slug) const{
        auto iter = m_slug_to_entry.find(slug);
        if (iter == m_slug_to_entry.end()){
            return (size_t)0 - 1;
        }
        return iter->second;
    }
    size_t search_index_by_name(const std::string& display_name) const{
        auto iter = m_display_name_to_entry.find(display_name);
        if (iter == m_display_name_to_entry.end()){
            return (size_t)0 - 1;
        }
        return iter->second;
    }
    void add_entry(StringSelectEntry entry){
        size_t index = m_list.size();
        StringSelectEntry& item = m_list.emplace_back(std::move(entry));

        std::map<std::string, size_t>::const_iterator iter0 = m_slug_to_entry.end();
        std::map<std::string, size_t>::const_iterator iter1 = m_display_name_to_entry.end();

        try{
            auto ret0 = m_slug_to_entry.emplace(item.slug, index);
            if (ret0.second){
                iter0 = ret0.first;
            }else{
                throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Duplicate Slug: " + item.slug);
            }
            auto ret1 = m_display_name_to_entry.emplace(item.display_name, index);
            if (ret1.second){
                iter1 = ret1.first;
            }else{
                throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Duplicate Display Name: " + item.display_name);
            }
        }catch (...){
            m_list.pop_back();
            if (iter0 != m_slug_to_entry.end()){
                m_slug_to_entry.erase(iter0);
            }
            if (iter1 != m_display_name_to_entry.end()){
                m_slug_to_entry.erase(iter1);
            }
            throw;
        }

        m_longest_text_length = std::max(m_longest_text_length, item.display_name.size());
    }
    size_t size() const { return m_list.size(); }
};



StringSelectDatabase::~StringSelectDatabase() = default;
StringSelectDatabase::StringSelectDatabase(StringSelectDatabase&&) noexcept = default;
StringSelectDatabase& StringSelectDatabase::operator=(StringSelectDatabase&&) noexcept = default;
StringSelectDatabase::StringSelectDatabase(const StringSelectDatabase&) = default;
StringSelectDatabase& StringSelectDatabase::operator=(const StringSelectDatabase&) = default;
StringSelectDatabase::StringSelectDatabase()
    : m_data(CONSTRUCT_TOKEN)
{}

size_t StringSelectDatabase::longest_text_length() const{
    return m_data->m_longest_text_length;
}
const std::vector<StringSelectEntry>& StringSelectDatabase::case_list() const{
    return m_data->m_list;
}
const StringSelectEntry& StringSelectDatabase::operator[](size_t index) const{
    return m_data->m_list[index];
}
size_t StringSelectDatabase::search_index_by_slug(const std::string& slug) const{
    return m_data->search_index_by_slug(slug);
}
size_t StringSelectDatabase::search_index_by_name(const std::string& display_name) const{
    return m_data->search_index_by_name(display_name);
}
void StringSelectDatabase::add_entry(StringSelectEntry entry){
    m_data->add_entry(std::move(entry));
}
size_t StringSelectDatabase::size() const{
    return m_data->size();
}

StringSelectDatabase create_string_select_database(const std::vector<std::string>& slugs){
    StringSelectDatabase database;
    for (const std::string& slug : slugs){
        // slug name is also the display name
        database.add_entry(StringSelectEntry(slug, slug));
    }
    return database;
}

bool load_json_to_string_select_database(const JsonValue& json, StringSelectDatabase& database){
    const JsonArray* json_array = json.to_array();
    std::vector<std::string> slugs;
    if (json_array == nullptr){
        return false;
    }
    for (const JsonValue& element : *json_array){
        const std::string* str = element.to_string();
        if (str == nullptr){
            return false;
        }
        slugs.push_back(*str);
    }
    database = create_string_select_database(slugs);
    return true;
}

static std::shared_ptr<const StringSelectDatabase> make_unowned(const StringSelectDatabase& database){
    return std::shared_ptr<const StringSelectDatabase>(std::shared_ptr<void>(), &database);
}



struct StringSelectCell::Data{
    mutable SpinLock m_lock;
    std::shared_ptr<const StringSelectDatabase> m_database;

    std::string m_default_slug;
    size_t m_default;
    size_t m_index;

    std::string m_chosen_slug;

    Data(std::shared_ptr<const StringSelectDatabase> database, size_t default_index)
        : m_database(std::move(database))
        , m_default(default_index)
        , m_index(default_index)
    {
        if (m_database == nullptr){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "The list of choices cannot be null.");
        }
        if (default_index >= m_database->size()){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Invalid Default Index: " + std::to_string(default_index));
        }
        m_default_slug = (*m_database)[default_index].slug;
        m_chosen_slug = m_default_slug;
    }
    Data(std::shared_ptr<const StringSelectDatabase> database, const std::string& default_slug)
        : m_database(std::move(database))
        , m_default(find_default(*m_database, default_slug))
        , m_index(m_default)
    {
        if (m_default < m_database->size()){
            m_default_slug = (*m_database)[m_default].slug;
            m_chosen_slug = m_default_slug;
        }
    }

    static size_t find_default(const StringSelectDatabase& database, const std::string& default_slug){
        if (default_slug.empty()){
            return 0;
        }
        size_t index = database.search_index_by_slug(default_slug);
        if (index == (size_t)0 - 1){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Invalid Default Slug: " + default_slug);
        }
        return index;
    }

    Snapshot snapshot() const{
        ReadSpinLock lg(m_lock);
        return {m_database, m_default, m_index};
    }

    //  Returns whether the choice changed.
    bool set_index(size_t index){
        WriteSpinLock lg(m_lock);
        return set_index_locked(index);
    }

    bool set_by_slug(const std::string& slug, bool& changed){
        WriteSpinLock lg(m_lock);
        size_t index = m_database->search_index_by_slug(slug);
        if (index == (size_t)0 - 1){
            return false;
        }
        changed = set_index_locked(index);
        return true;
    }

    bool set_by_name(const std::string& display_name, bool& changed){
        WriteSpinLock lg(m_lock);
        size_t index = m_database->search_index_by_name(display_name);
        if (index == (size_t)0 - 1){
            return false;
        }
        changed = set_index_locked(index);
        return true;
    }

    bool set_index_locked(size_t index){
        if (index >= m_database->case_list().size()){
            index = m_default;
        }
        m_chosen_slug = (*m_database)[index].slug;
        if (index == m_index){
            return false;
        }
        m_index = index;
        return true;
    }

    bool load_json(const JsonValue& json){
        const std::string* str = json.to_string();
        if (str == nullptr){
            return false;
        }
        bool changed = false;
        return set_by_slug(*str, changed);
    }
    JsonValue to_json() const{
        ReadSpinLock lg(m_lock);
        return (*m_database)[m_index].slug;
    }
    void restore_defaults(){
        WriteSpinLock lg(m_lock);
        m_index = m_default;
        m_chosen_slug = m_default_slug;
    }

    void set_database(
        std::shared_ptr<const StringSelectDatabase> database,
        const std::string& default_slug
    ){
        if (database == nullptr || database->size() == 0){
            throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "The list of choices cannot be empty.");
        }
        size_t default_index = find_default(*database, default_slug);
        std::string new_default_slug = (*database)[default_index].slug;

        WriteSpinLock lg(m_lock);
        size_t index = database->search_index_by_slug(m_chosen_slug);
        if (index == (size_t)0 - 1){
            index = default_index;
        }
        //  Swap so that the old list is freed after the lock is released.
        m_database.swap(database);
        m_default_slug.swap(new_default_slug);
        m_default = default_index;
        m_index = index;
    }
};





StringSelectCell::~StringSelectCell() = default;


StringSelectCell::StringSelectCell(
    const StringSelectDatabase& database,
    LockMode lock_while_running,
    size_t default_index
)
    : UiState<StringSelectCell, ConfigOption>(lock_while_running)
    , m_data(CONSTRUCT_TOKEN, make_unowned(database), default_index)
{}
StringSelectCell::StringSelectCell(
    const StringSelectDatabase& database,
    LockMode lock_while_running,
    const std::string& default_slug
)
    : UiState<StringSelectCell, ConfigOption>(lock_while_running)
    , m_data(CONSTRUCT_TOKEN, make_unowned(database), default_slug)
{}
StringSelectCell::StringSelectCell(
    std::shared_ptr<const StringSelectDatabase> database,
    LockMode lock_while_running,
    size_t default_index
)
    : UiState<StringSelectCell, ConfigOption>(lock_while_running)
    , m_data(CONSTRUCT_TOKEN, std::move(database), default_index)
{}


StringSelectCell::Snapshot StringSelectCell::snapshot() const{
    return m_data->snapshot();
}

size_t StringSelectCell::default_index() const{
    ReadSpinLock lg(m_data->m_lock);
    return m_data->m_default;
}
std::string StringSelectCell::default_slug() const{
    ReadSpinLock lg(m_data->m_lock);
    return m_data->m_default_slug;
}

size_t StringSelectCell::index() const{
    ReadSpinLock lg(m_data->m_lock);
    return m_data->m_index;
}
std::string StringSelectCell::slug() const{
    Snapshot current = snapshot();
    return (*current.database)[current.index].slug;
}
std::string StringSelectCell::display_name() const{
    Snapshot current = snapshot();
    return (*current.database)[current.index].display_name;
}
StringSelectEntry StringSelectCell::entry() const{
    Snapshot current = snapshot();
    return (*current.database)[current.index];
}

void StringSelectCell::set_by_index(size_t index){
    if (m_data->set_index(index)){
        report_value_changed(this);
    }
}
std::string StringSelectCell::set_by_slug(const std::string& slug){
    bool changed = false;
    if (!m_data->set_by_slug(slug, changed)){
        return "Invalid Slug: " + slug;
    }
    if (changed){
        report_value_changed(this);
    }
    return "";
}
std::string StringSelectCell::set_by_name(const std::string& display_name){
    bool changed = false;
    if (!m_data->set_by_name(display_name, changed)){
        return "Invalid Name: " + display_name;
    }
    if (changed){
        report_value_changed(this);
    }
    return "";
}

std::shared_ptr<const StringSelectDatabase> StringSelectCell::database() const{
    ReadSpinLock lg(m_data->m_lock);
    return m_data->m_database;
}
void StringSelectCell::set_database(
    std::shared_ptr<const StringSelectDatabase> database,
    const std::string& default_slug
){
    m_data->set_database(std::move(database), default_slug);
    report_value_changed(this);
}

void StringSelectCell::restore_defaults(){
    m_data->restore_defaults();
    report_value_changed(this);
}
JsonValue StringSelectCell::to_json() const{
    return m_data->to_json();
}
void StringSelectCell::load_json(const JsonValue& json){
    if (m_data->load_json(json)){
        report_value_changed(this);
    }
}





















}
