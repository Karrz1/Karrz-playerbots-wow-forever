// Latin American Spanish bot surnames (esMX): taquería and antojitos, lucha libre, Mexican slang, Día de Muertos and folklore.
// Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& MexicanSurnames()
{
    static std::vector<Name> const names = {
        // ---- taquería and antojitos ---------------------------------------------------------------------------------
        { "Tacos", kAny }, { "Elote", kAny }, { "Chilaquiles", kAny }, { "Guacamole", kAny }, { "Tamal", kAny },
        { "Pozole", kAny }, { "Quesadilla", kAny }, { "Tlayuda", kAny }, { "Mole", kAny }, { "Esquites", kAny },
        { "Alpastor", kAny }, { "Chicharrón", kAny }, { "Churro", kAny }, { "Horchata", kAny }, { "Jamaica", kAny },
        { "Picosito", kAny }, { "Habanero", kAny }, { "Jalapeño", kAny }, { "Tortillas", kAny }, { "Concha", kAny },
        // ---- lucha libre --------------------------------------------------------------------------------------------
        { "Enmascarado", kAny }, { "Rudo", kAny }, { "Técnico", kAny }, { "Plancha", kAny }, { "Volador", kAny },
        { "Mascarita", kAny }, { "Superbarrio", kAny }, { "Cuadrilátero", kAny }, { "Ringuero", kAny }, { "Quebrantahuesos", kAny },
        // ---- slang and everyday -------------------------------------------------------------------------------------
        { "Chido", kAny }, { "Neta", kAny }, { "Fresa", kAny }, { "Chapulín", kAny }, { "Chamba", kAny },
        { "Desmadre", kAny }, { "Cotorreo", kAny }, { "Mitotero", kAny }, { "Chismoso", kAny }, { "Botanero", kAny },
        { "Chilango", kAny }, { "Norteño", kAny }, { "Ranchero", kAny }, { "Mariachi", kAny }, { "Tianguis", kAny },
        { "Pachanga", kAny }, { "Fiaca", kAny }, { "Godín", kAny }, { "Chambeador", kAny }, { "Compadre", kAny },
        // ---- gamer slang --------------------------------------------------------------------------------------------
        { "Manco", kAny }, { "Lagoso", kAny }, { "Looteador", kAny }, { "Pulleado", kAny }, { "Afkero", kAny },
        // ---- Día de Muertos and folklore ----------------------------------------------------------------------------
        { "Calaverita", kAny }, { "Cempasúchil", kAny }, { "Alebrije", kAny }, { "Nahual", kAny }, { "Chaneque", kAny },
        { "Xoloitzcuintle", kAny }, { "Ajolote", kAny }, { "Quetzal", kAny }, { "Jaguar", kAny }, { "Águila", kAny },
        { "Piñatero", kAny }, { "Mezcalero", kAny }, { "Tepiteño", kAny }, { "Zocalero", kAny }, { "Vecindario", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
