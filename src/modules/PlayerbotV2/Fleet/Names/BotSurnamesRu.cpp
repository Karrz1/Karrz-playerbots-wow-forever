// Russian bot surnames (ruRU): gamer slang and everyday jokes turned into family names, in the male and the female form
// (Пивоваров / Пивоварова), plus a few that are the same for both (-ко, -ых). Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& RussianSurnames()
{
    static std::vector<Name> const names = {
        // ---- gamer slang, male / female --------------------------------------------------------------------------------
        { "Нагибаторов", kMale }, { "Нагибаторова", kFemale }, { "Донатов", kMale }, { "Донатова", kFemale },
        { "Лутов", kMale }, { "Лутова", kFemale }, { "Фармилов", kMale }, { "Фармилова", kFemale },
        { "Танкистов", kMale }, { "Танкистова", kFemale }, { "Хилкин", kMale }, { "Хилкина", kFemale },
        { "Вайпов", kMale }, { "Вайпова", kFemale }, { "Пулов", kMale }, { "Пулова", kFemale },
        { "Агров", kMale }, { "Агрова", kFemale }, { "Критов", kMale }, { "Критова", kFemale },
        { "Лагов", kMale }, { "Лагова", kFemale }, { "Афкин", kMale }, { "Афкина", kFemale },
        { "Респов", kMale }, { "Респова", kFemale }, { "Бафов", kMale }, { "Бафова", kFemale },
        { "Задротов", kMale }, { "Задротова", kFemale }, { "Нубов", kMale }, { "Нубова", kFemale },
        // ---- food and drink, male / female ------------------------------------------------------------------------------
        { "Пивоваров", kMale }, { "Пивоварова", kFemale }, { "Пельменев", kMale }, { "Пельменева", kFemale },
        { "Борщов", kMale }, { "Борщова", kFemale }, { "Блинов", kMale }, { "Блинова", kFemale },
        { "Огурцов", kMale }, { "Огурцова", kFemale }, { "Квасов", kMale }, { "Квасова", kFemale },
        { "Сметанин", kMale }, { "Сметанина", kFemale }, { "Пирожков", kMale }, { "Пирожкова", kFemale },
        { "Самоваров", kMale }, { "Самоварова", kFemale }, { "Шашлыков", kMale }, { "Шашлыкова", kFemale },
        // ---- heroic and folk, male / female ----------------------------------------------------------------------------
        { "Богатырёв", kMale }, { "Богатырёва", kFemale }, { "Медведев", kMale }, { "Медведева", kFemale },
        { "Волков", kMale }, { "Волкова", kFemale }, { "Морозов", kMale }, { "Морозова", kFemale },
        { "Громов", kMale }, { "Громова", kFemale }, { "Буранов", kMale }, { "Буранова", kFemale },
        { "Кощеев", kMale }, { "Кощеева", kFemale }, { "Змеев", kMale }, { "Змеева", kFemale },
        { "Ворчунов", kMale }, { "Ворчунова", kFemale }, { "Лентяев", kMale }, { "Лентяева", kFemale },
        { "Везунчиков", kMale }, { "Везунчикова", kFemale }, { "Растяпин", kMale }, { "Растяпина", kFemale },
        // ---- the same for both ---------------------------------------------------------------------------------------
        { "Нагибенко", kAny }, { "Лутенко", kAny }, { "Фармиленко", kAny }, { "Вайпенко", kAny }, { "Борщенко", kAny },
        { "Лагающих", kAny }, { "Седых", kAny }, { "Толстых", kAny }, { "Удалых", kAny }, { "Шальных", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
