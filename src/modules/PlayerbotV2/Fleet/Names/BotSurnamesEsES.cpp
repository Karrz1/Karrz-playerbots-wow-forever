// Spanish bot surnames (esES): tapas and the bar, cuñado humour, place puns (Manchego, Conquense), Spanish gamer slang and a
// few heroic ones. One word each, like the core's own surnames. Not consumed: bots may share a surname.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& SpanishSurnames()
{
    static std::vector<Name> const names = {
        // ---- tapas and the bar --------------------------------------------------------------------------------------
        { "Croqueta", kAny }, { "Tortillas", kAny }, { "Paella", kAny }, { "Jamón", kAny }, { "Chorizo", kAny },
        { "Calamares", kAny }, { "Gazpacho", kAny }, { "Bravas", kAny }, { "Churros", kAny }, { "Sangría", kAny },
        { "Cañas", kAny }, { "Vermut", kAny }, { "Pincho", kAny }, { "Boquerón", kAny }, { "Salmorejo", kAny },
        { "Torrezno", kAny }, { "Bocatas", kAny }, { "Callos", kAny }, { "Ensaimada", kAny }, { "Turrón", kAny },
        // ---- cuñado and everyday ------------------------------------------------------------------------------------
        { "Cuñadez", kAny }, { "Siesta", kAny }, { "Chanclas", kAny }, { "Pijama", kAny }, { "Botijo", kAny },
        { "Sobremesa", kAny }, { "Sofalero", kAny }, { "Madrugón", kAny }, { "Tupper", kAny }, { "Mandao", kAny },
        { "Liante", kAny }, { "Pelmazo", kAny }, { "Fiestero", kAny }, { "Vacilón", kAny }, { "Tardón", kAny },
        { "Gruñón", kAny }, { "Gafe", kAny }, { "Chapuzas", kAny }, { "Mañoso", kAny }, { "Cabezón", kAny },
        // ---- gamer slang --------------------------------------------------------------------------------------------
        { "Mancoso", kAny }, { "Lagueado", kAny }, { "Looteador", kAny }, { "Pulleador", kAny }, { "Wipeado", kAny },
        { "Tanquete", kAny }, { "Curandero", kAny }, { "Afkero", kAny }, { "Rusheador", kAny }, { "Noobete", kAny },
        // ---- places and puns ----------------------------------------------------------------------------------------
        { "Manchego", kAny }, { "Botellón", kAny }, { "Ventormenta", kAny }, { "Barrero", kAny }, { "Siestero", kAny },
        { "Conquense", kAny }, { "Pueblerino", kAny }, { "Feriante", kAny }, { "Tapeador", kAny }, { "Albaceteño", kAny },
        // ---- heroic -------------------------------------------------------------------------------------------------
        { "Rompehierro", kAny }, { "Mataleones", kAny }, { "Tizona", kAny }, { "Campeador", kAny }, { "Aceroduro", kAny },
        { "Llamaroja", kAny }, { "Sombranegra", kAny }, { "Vientonorte", kAny }, { "Lunaplata", kAny }, { "Peñafuerte", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
