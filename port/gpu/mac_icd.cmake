# The driver's manifest, pointing at the driver beside xsg-gpu (../../ from vulkan/icd.d) instead of the SDK's lib/.
file(READ ${IN} json)
string(REGEX REPLACE "\"library_path\"[ \t]*:[ \t]*\"[^\"]*/([^\"/]+)\"" "\"library_path\": \"../../\\1\"" json "${json}")
file(WRITE ${OUT} "${json}")
