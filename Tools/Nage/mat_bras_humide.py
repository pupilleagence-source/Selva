# Selva - nage : matériau de surcouche des bras de nage en surface (M_BrasHumide).
# Teinte humide bleutée (mode Modulate : multiplie l'image) sur la partie des bras sous la ligne d'eau.
# La ligne est donnée par rapport à la caméra (paramètre LigneEau, cm, négatif = sous l'œil), recalculée
# chaque image par USelvaSwimComponent ; Fondu = épaisseur de la transition (cm), Force = 0..1.
# Lancer : UnrealEditor-Cmd.exe Selva.uproject -run=pythonscript -script=Tools/Nage/mat_bras_humide.py -unattended -nullrhi
import unreal

PATH = "/Game/Materials/Nage"
NAME = "M_BrasHumide"
full = PATH + "/" + NAME
at = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
if unreal.EditorAssetLibrary.does_asset_exist(full):
    unreal.EditorAssetLibrary.delete_asset(full)
mat = at.create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MODULATE)
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", False)
mat.set_editor_property("used_with_skeletal_mesh", True)


def node(cls, x, y):
    return mel.create_material_expression(mat, cls, x, y)


wp = node(unreal.MaterialExpressionWorldPosition, -1200, 0)
cam = node(unreal.MaterialExpressionCameraPositionWS, -1200, 150)
rel = node(unreal.MaterialExpressionSubtract, -1000, 50)
mel.connect_material_expressions(wp, "", rel, "A")
mel.connect_material_expressions(cam, "", rel, "B")
z = node(unreal.MaterialExpressionComponentMask, -850, 50)
z.set_editor_property("r", False)
z.set_editor_property("g", False)
z.set_editor_property("b", True)
mel.connect_material_expressions(rel, "", z, "")

ligne = node(unreal.MaterialExpressionScalarParameter, -850, 200)
ligne.set_editor_property("parameter_name", "LigneEau")
ligne.set_editor_property("default_value", -1000.0)
below = node(unreal.MaterialExpressionSubtract, -650, 100)  # LigneEau - z (> 0 sous l'eau)
mel.connect_material_expressions(ligne, "", below, "A")
mel.connect_material_expressions(z, "", below, "B")
fondu = node(unreal.MaterialExpressionScalarParameter, -650, 250)
fondu.set_editor_property("parameter_name", "Fondu")
fondu.set_editor_property("default_value", 1.0)
div = node(unreal.MaterialExpressionDivide, -480, 150)
mel.connect_material_expressions(below, "", div, "A")
mel.connect_material_expressions(fondu, "", div, "B")
sat = node(unreal.MaterialExpressionSaturate, -330, 150)
mel.connect_material_expressions(div, "", sat, "")
force = node(unreal.MaterialExpressionScalarParameter, -330, 300)
force.set_editor_property("parameter_name", "Force")
force.set_editor_property("default_value", 1.0)
alpha = node(unreal.MaterialExpressionMultiply, -180, 200)
mel.connect_material_expressions(sat, "", alpha, "A")
mel.connect_material_expressions(force, "", alpha, "B")

one = node(unreal.MaterialExpressionConstant3Vector, -330, -150)
one.set_editor_property("constant", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
teinte = node(unreal.MaterialExpressionVectorParameter, -330, -20)
teinte.set_editor_property("parameter_name", "Teinte")
teinte.set_editor_property("default_value", unreal.LinearColor(0.52, 0.72, 0.78, 1.0))
lerp = node(unreal.MaterialExpressionLinearInterpolate, 0, 0)
mel.connect_material_expressions(one, "", lerp, "A")
mel.connect_material_expressions(teinte, "", lerp, "B")
mel.connect_material_expressions(alpha, "", lerp, "Alpha")
mel.connect_material_property(lerp, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

mel.recompile_material(mat)
ok = unreal.EditorAssetLibrary.save_loaded_asset(mat, False)
unreal.log("[BrasHumide] %s saved=%s" % (full, ok))
