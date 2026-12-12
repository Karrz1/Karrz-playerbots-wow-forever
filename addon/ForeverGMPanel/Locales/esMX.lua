-- ForeverGM Panel — Spanish (Mexico). Uses the Spanish (Spain) table and only overrides what is said differently in
-- Latin America (presionar instead of pulsar, mouse instead of ratón, Shift / Enter as printed on the keyboard).
-- Credits: Tempritscher

FGM_LOCALES = FGM_LOCALES or {}

FGM_LOCALES.esMX = setmetatable({
    ["Asks the server for every match (a number is taken as an ID). Enter in the field does the same."] = "Pide al servidor todas las coincidencias (un número se toma como ID). Presionar Enter en el campo hace lo mismo.",
    ["Type a name or an ID and press Enter."] = "Escribe un nombre o un ID y presiona Enter.",
    ["In combat: press Enter to send %s"] = "En combate: presiona Enter para enviar %s",
    ["Ready. Hover any button to see the command it sends."] = "Listo. Pasa el mouse sobre un botón para ver el comando que envía.",
    ["Sends the command as if you typed it. Dangerous commands ask first. Enter does the same."] = "Envía el comando como si lo hubieras escrito. Los comandos peligrosos piden confirmación. Enter hace lo mismo.",
    ["Type a command above and click Save to keep it here."] = "Escribe un comando arriba y haz clic en Guardar para tenerlo aquí.",
    ["No favourites yet. Select a creature and click the star."] = "Aún no hay favoritos. Elige una criatura y haz clic en la estrella.",
    ["Click the tab again to ask the server for the spawns around you."] = "Vuelve a hacer clic en la pestaña para pedir al servidor lo que hay a tu alrededor.",
    ["Item name or ID — Shift+click an item to insert it"] = "Nombre o ID del objeto — Shift+clic en un objeto para insertarlo",
    ["No favourites yet. Select an item and click the star."] = "Aún no hay favoritos. Elige un objeto y haz clic en la estrella.",
    ["No favourites yet. Select an object and click the star."] = "Aún no hay favoritos. Elige un objeto y haz clic en la estrella.",
    ["Click the tab again to ask the server for the objects around you."] = "Vuelve a hacer clic en la pestaña para pedir al servidor los objetos a tu alrededor.",
    ["No bookmarks yet. Stand somewhere nice, type a name and click Save Here."] = "Aún no hay marcadores. Párate en un buen lugar, escribe un nombre y haz clic en Guardar aquí.",
    ["%d results. Mouse wheel scrolls, Shift + wheel a whole page."] = "%d resultados. La rueda del mouse desplaza, Shift + rueda una página entera.",
    ["Drag: turn · Wheel: zoom"] = "Arrastrar: girar · Rueda del mouse: zoom",
    ["Name of this spot"] = "Nombre de este lugar",
}, { __index = function(_, key) return FGM_LOCALES.esES and FGM_LOCALES.esES[key] end })
