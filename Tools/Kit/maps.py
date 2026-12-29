"""Create sample maps in a fresh, content-only NightShift project with UE 5.9 Python."""
import os
import unreal as ue

if not os.path.isfile(os.path.join(ue.Paths.project_dir(), "KitProbe.empty")):
    raise RuntimeError("Run through Shift.ps1 in a new authoring project")
actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
maps = ue.EditorLoadingAndSavingUtils
base = "/Game/NightShift"


def component(actor, cls):
    value = actor.get_component_by_class(cls)
    if not value:
        raise RuntimeError("Missing component " + str(cls))
    return value


family = "NS"
palette = {}


def materials():
    directory = base + "/Colors"
    tools = ue.AssetToolsHelpers.get_asset_tools()
    source = ue.load_asset("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")
    library = ue.MaterialEditingLibrary
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    presets = {
        "Deck": (0.05, 0.083, 0.129), "Rim": (0.091, 0.162, 0.232),
        "Accent": (0.012, 0.72, 0.65), "Guard": (1.0, 0.32, 0.025),
        "Copper": (0.79,0.205,0.071), "Arm": (1.,.049,.057), "Reed": (.23,.32,.35),
        "Porcelain": (.71,.805,.84), "Paint": (.19,.29,.40), "Glass": (.016,.089,.113),
        "Basin": (.009,.032,.058), "Sea": (.014,.084,.141), "Ochre": (.62,.256,.026),
        "Cover": (0.25, 0.38, 0.45), "Wall": (0.016, 0.032, 0.056),
    }
    for key, rgb in presets.items():
        name = "MI_" + family + "_" + key
        if assets.does_asset_exist(directory + "/" + name):
            raise RuntimeError("Expected an empty sample directory")
        inst = tools.create_asset(name, directory, ue.MaterialInstanceConstant, ue.MaterialInstanceConstantFactoryNew())
        library.set_material_instance_parent(inst, source)
        if not library.set_material_instance_vector_parameter_value(inst, "Color", ue.LinearColor(*rgb, 1.0)):
            raise RuntimeError("Engine basic shape material has no Color parameter")
        library.update_material_instance(inst)
        if not assets.save_loaded_asset(inst):
            raise RuntimeError("Cannot save " + name)
        palette[key] = inst



    if os.path.isfile(os.path.join(ue.Paths.project_dir(),"UseDraft.empty")):
        for a,b in [("Gold","Guard"),("Mint","Accent"),("Lime","Accent"),("Ice","Porcelain"),("Strip","Cover"),("Red","Arm")]:
            palette[a]=palette[b]
        return
    # A single unlit parent serves every luminous trim material. It never contributes gameplay light.
    parent=tools.create_asset("M_NS_Lens",directory,ue.Material,ue.MaterialFactoryNew())
    parent.set_editor_property("shading_model",ue.MaterialShadingModel.MSM_UNLIT)
    tint=library.create_material_expression(parent,ue.MaterialExpressionVectorParameter,-380,-20)
    tint.set_editor_property("parameter_name","Radiance")
    tint.set_editor_property("default_value",ue.LinearColor(1.,1.,1.,1.))
    if not library.connect_material_property(tint,"",ue.MaterialProperty.MP_EMISSIVE_COLOR):
        raise RuntimeError("Cannot connect lamp lens material")
    library.recompile_material(parent)
    if not assets.save_loaded_asset(parent):
        raise RuntimeError("Cannot save lens material")
    for tag,col in [("Mint",(.024,1.55,1.15)),("Lime",(.57,.95,.81)),("Gold",(2.8,.795,.13)),
                    ("Strip",(.27,.5,.82)),("Red",(4.,.025,.009)),("Ice",(.8,1.24,1.7))]:
        inst=tools.create_asset("MI_NS_"+tag,directory,ue.MaterialInstanceConstant,ue.MaterialInstanceConstantFactoryNew())
        library.set_material_instance_parent(inst,parent)
        if not library.set_material_instance_vector_parameter_value(inst,"Radiance",ue.LinearColor(*col,1.)):
            raise RuntimeError("No Radiance parameter")
        library.update_material_instance(inst)
        if not assets.save_loaded_asset(inst):
            raise RuntimeError("Cannot save "+tag)
        palette[tag]=inst


def level(name,caption,sealed=False,cover=False,trial=False):
    world=maps.new_blank_map(False)
    if not world:
        raise RuntimeError("No blank map")
    world.get_world_settings().set_editor_property("default_game_mode",ue.EditorAssetLibrary.load_blueprint_class(base+"/BP_ShiftMode"))
    cube=ue.load_asset("/Engine/BasicShapes/Cube.Cube")
    drum=ue.load_asset("/Engine/BasicShapes/Cylinder.Cylinder")
    at=ue.Vector

    def place(cls,x,y,z,facing=0):
        actor=actors.spawn_actor_from_class(cls,at(x,y,z),ue.Rotator(roll=0,pitch=0,yaw=facing))
        if not actor:
            raise RuntimeError("Cannot place "+str(cls))
        return actor

    def box(label,pos,size,tone,solid=False,angle=0,round_base=False):
        obj=place(ue.StaticMeshActor,*pos,angle)
        c=component(obj,ue.StaticMeshComponent)
        c.set_static_mesh(drum if round_base else cube)
        c.set_material(0,palette[tone])
        c.set_collision_profile_name("BlockAll" if solid else "NoCollision")
        obj.set_actor_scale3d(ue.Vector(*(v/100. for v in size)))
        obj.set_actor_label(label)
        obj.set_folder_path("Station/"+label.partition(" ")[0])
        return obj

    def lamp(x,y,z,col,cd,reach):
        obj=place(ue.PointLight,x,y,z)
        c=component(obj,ue.PointLightComponent)
        c.set_mobility(ue.ComponentMobility.MOVABLE)
        c.set_editor_property("cast_shadows",False)
        c.set_intensity_units(ue.LightUnits.CANDELAS)
        c.set_intensity(cd)
        c.set_attenuation_radius(reach)
        c.set_light_color(ue.LinearColor(*col,1.))
        obj.set_actor_label("Accent only")
        obj.set_folder_path("Lights")
        return obj

    box("Canal water",(0,0,-172),(5000,6000,10),"Basin")
    box("Canal sluice",(0,0,-165),(530,5800,6),"Sea")
    for column in range(-6,7):
        for row in range(-3,4):
            y=row*380+((67*column+151*row)%290)
            length=37+((103*column+37*row)%140)
            box("Canal ripple",(36*column,y,-159),(2+column%4,length,3),"Rim" if row%2 else "Glass")
    box("Bridge road",(0,0,-31),(500,116,62),"Paint",True)
    for sign,tone,rim in [(-1,"Accent","Mint"),(1,"Guard","Gold")]:
        box("Dock platform",(sign*816,0,-60),(1132,990,120),"Deck",True)
        box("Dock end wall",(sign*1190,0,48),(16,990,96),"Rim",True)
        box("Bridge rail",(0,sign*66,26),(500,16,52),"Rim",True)
        box("Bridge guide",(0,sign*51,1),(500,4,2),tone)
        for h in range(11):
            box("Bridge sleeper",(-225+45*h,sign*30,1),(4,16,2),"Rim")
        for h in range(7):
            box("Bridge stripe",(-207+69*h,sign*66,53),(48,8,3),"Strip")
        for edge in (-1,1):
            box("Dock parapet",(sign*816,487*edge,41),(1132,16,82),"Rim",True)
            box("Dock breakwater",(sign*256,276*edge,38),(12,436,76),"Rim",True)
            box("Dock rim",(sign*816,487*edge,86),(1132,24,10),"Wall")
            box("Dock gutter",(sign*811,462*edge,2),(1070,11,4),"Wall")
            box("Dock edge",(sign*256,274*edge,78),(20,427,8),"Wall")
            for k in range(6):
                box("Dock lantern",(sign*(335+140*k),487*edge,93),(51,9,5),"Strip")
            for k in range(3):
                box("Dock marker",(sign*256,edge*(112+135*k),85),(10,29,6),rim)
            box("Pile support",(sign*250,edge*95,-76),(73,73,206),"Wall",round_base=True)
            box("Pile crown",(sign*250,edge*95,28),(80,80,14),"Rim",round_base=True)
        for k in range(3):
            x=(515+148*k)*sign
            box("Queue bay",(x,-sign*150,.8),(123,113,1.6),"Rim")
            box("Queue inset",(x,-sign*150,1.5),(112,99,1.1),"Deck")
            box("Queue signal",(x,-sign*207,2),(108,8,2.7),rim)
            box("Queue pad",(x,-sign*254,2),(18,9,2),tone)
            for h in range(k+1):
                box("Queue rank",(x+(h-.5*k)*18,-sign*240,2),(10,11,2),"Porcelain")
        box("Departure pad",(sign*515,sign*150,1),(106,106,2),"Rim")
        for k in range(5):
            for edge in (-1,1):
                box("Departure arrow",((515+k*106)*sign,sign*150+edge*12,2.5),(39,9,3),
                    "Porcelain" if k==0 else "Paint",angle=-sign*edge*46)
        for k in range(7):
            box("Dock center seam",(sign*(377+k*105),0,1),(70,4,2),"Rim")
        for edge in (-1,1):
            for k in range(5):
                box("Dock cable",((405+155*k)*sign,340*edge,1),(135,5,2),"Rim")
            for k in range(2):
                x=(400+575*k)*sign
                box("Power block",(x,edge*391,33),(109,93,66),"Wall")
                box("Power cover",(x,edge*391,71),(119,104,12),"Rim")
                for h in range(5):
                    box("Power grille",(x-36+h*18,edge*391,79),(8,68,5),"Wall")
                box("Power indicator",(x,edge*342,49),(69,4,7),rim)
        for y in (-302,302):
            box("Cable conduit",(sign*986,y,5),(180,16,10),"Wall")
        for k in range(8):
            box("Margin hatched",(sign*(858+k*28),-sign*150,2),(7,101,2),"Paint",angle=24)
        box("Tunnel foundation",(sign*954,-933,-74),(1295,846,100),"Wall")
        for i in range(4):
            x=(520+i*217)*sign
            h=104+(i%3)*86
            box("Tunnel stack",(x,-833,h*.5-38),(196,448,h),"Glass" if i%2 else "Deck")
            box("Tunnel rail",(x,-613,h-67),(149,13,11),rim)
            for row in range(4):
                box("Tunnel ridge",(x,-650-row*52,h-31),(170,20,15),"Rim")
        lamp(sign*581,-sign*271,215,(.06,1.,.74) if sign<0 else (1.,.36,.047),21,530)
        lamp(sign*170,393,55,(.03,.63,.93),8,365)


    # Road guard and listening room. The baffle below is the only new Visibility blocker in NS_Cover.
    box("Lookout foundation",(0,-699,-75),(562,356,146),"Wall")
    box("Lookout cabin",(0,-717,78),(534,307,157),"Rim")
    box("Lookout roof",(0,-718,159),(573,328,23),"Wall")
    box("Lookout skylight",(0,-716,175),(355,147,9),"Rim")
    for s in (-1,1):
        box("Lookout brace",(s*180,-538,83),(85,91,168),"Rim")
        box("Lookout inset",(s*180,-490,83),(55,12,132),"Wall")
        box("Lookout frame",(s*180,-481,87),(10,7,85),"Gold" if sealed else "Mint")
        for i in range(5):
            box("Lookout louver",(s*(36+i*41),-716,182),(16,126,9),"Glass")
    box("Lookout vent",(0,-521,85),(255,10,122),"Wall" if sealed else "Glass")
    for j in range(4):
        box("Lookout slat",(0,-510,45+27*j),(235,15,22 if sealed else 7),"Copper" if sealed else "Paint")
    box("Lookout bracket",(0,-472,61),(95,75,120),"Wall",round_base=True)
    box("Lookout sensor",(0,-467,131),(99,89,61),"Porcelain")
    box("Lookout lens",(0,-419,135),(72,12,36),"Wall")
    box("Lookout iris",(0,-407,135),(36,13,21),"Gold" if sealed else "Mint")
    for s in (-1,1):
        box("Lookout pin",(s*55,-467,131),(11,54,45),"Copper")
    if cover:
        # Tall and broad enough to interrupt every ray, placed far outside the travel lane.
        box("Baffle occluder",(0,-202,101),(464,19,202),"Copper",True)
        box("Baffle cap",(0,-202,206),(474,32,11),"Porcelain")
        for i in range(-4,5):
            box("Baffle slat",(i*51,-188,107),(18,10,156),"Ochre")
    for s in (-1,1):
        box("Signal bollard",(0,s*81,100),(29,28,204),"Wall")
        box("Signal post",(0,s*81,178),(39,32,60),"Copper")
        box("Signal tip",(0,s*81,211),(29,32,11),"Ice")
        for x in (-330,330):
            box("Sensor base",(x,s*72,25),(19,17,50),"Wall")
            box("Sensor diode",(x,s*72,53),(19,17,6),"Lime")

    nav=place(ue.NavMeshBoundsVolume,0,0,30)
    nav.set_actor_label("Dynamic Recast bounds")
    _,ext=nav.get_actor_bounds(False)
    nav.set_actor_scale3d(ue.Vector(1360/ext.x,690/ext.y,360/ext.z))
    gate_class=ue.EditorAssetLibrary.load_blueprint_class(base+"/BP_ShiftGate")
    pod_class=ue.EditorAssetLibrary.load_blueprint_class(base+"/BP_Courier")
    gate=place(gate_class,0,0,0)
    gate.set_editor_property("auto_receive_input",ue.AutoReceiveInput.PLAYER0)
    gate.set_editor_property("Scenario",caption)
    gate.set_editor_property("Limited",trial)
    gate.set_editor_property("Reserve",8.0)
    gate.set_actor_label("01 Checkpoint")
    component(gate,ue.PortEchoGateComponent).set_editor_property("open_fraction",0.0 if sealed else 1.0)
    component(gate,ue.StaticMeshComponent).set_material(0,palette["Arm"])
    for sign,tone in [(-1,"Accent"),(1,"Guard")]:
        for i in range(3):
            p=place(pod_class,sign*(515+i*148),-sign*150,72,0 if sign<0 else 180)
            p.set_actor_label(("A" if sign<0 else "B")+str(i+1))
            p.set_folder_path("Convoy")
            p.set_editor_property("GateActor",gate)
            p.set_editor_property("JoinDelay",1.15+i*.17+(.07 if sign>0 else 0.0))
            p.set_editor_property("auto_possess_ai",ue.AutoPossessAI.PLACED_IN_WORLD_OR_SPAWNED)
            component(p,ue.CapsuleComponent).set_capsule_size(34,70)
            component(p,ue.OneLaneDriverComponent)
            for c in p.get_components_by_class(ue.StaticMeshComponent):
                key=c.get_name().split("_GEN_VARIABLE")[0]
                c.set_material(0,palette[{"Hull":tone,"Cab":"Wall","Stripe":"Porcelain","Skirt":"Wall","LampA":"Ice","LampB":"Ice"}[key]])
            ue.log("KIT_POD "+str(p.get_actor_location())+" "+str(p.get_editor_property("JoinDelay")))

    for pitch,angle,strength,col in [(-54,-45,1.62,(.69,.81,1.0)),(-21,117,1.08,(.61,.73,1))]:
        light=actors.spawn_actor_from_class(ue.DirectionalLight,at(0,0,900),
            ue.Rotator(roll=0,pitch=pitch,yaw=angle))
        c=component(light,ue.DirectionalLightComponent)
        c.set_mobility(ue.ComponentMobility.MOVABLE)
        c.set_intensity(strength)
        c.set_light_color(ue.LinearColor(*col,1.))
        if pitch==-21:
            c.set_editor_property("cast_shadows",False)
    pos=at(0,1540,1610)
    rot=ue.MathLibrary.find_look_at_rotation(pos,at(0,-72,8))
    actors.spawn_actor_from_class(ue.PlayerStart,at(0,2150,110),rot)
    camera=actors.spawn_actor_from_class(ue.CameraActor,pos,rot)
    camera.set_editor_property("auto_activate_for_player",ue.AutoReceiveInput.PLAYER0)
    lens=component(camera,ue.CameraComponent)
    lens.set_field_of_view(56.0)
    pp=lens.get_editor_property("post_process_settings")
    for key,val in (("auto_exposure_method",ue.AutoExposureMethod.AEM_MANUAL),
                    ("auto_exposure_apply_physical_camera_exposure",False),
                    ("auto_exposure_bias",0.0),("bloom_intensity",.16)):
        pp.set_editor_property("override_"+key,True)
        pp.set_editor_property(key,val)
    lens.set_editor_property("post_process_settings",pp)
    lens.set_editor_property("post_process_blend_weight",1.)
    if not maps.save_map(world,base+"/"+name):
        raise RuntimeError("Cannot save "+name)
    ue.log("KIT_MAP_OK "+name)


if os.path.isfile(os.path.join(ue.Paths.project_dir(),"UseColors.empty")):
    for path in ue.EditorAssetLibrary.list_assets(base+"/Colors",recursive=False,include_folder=False):
        if "/MI_NS_" in path:
            palette[path.split("/MI_NS_")[1].split(".")[0]]=ue.load_asset(path)
else:
    materials()
level("NS_Exposed","01   /   Open vent")
level("NS_Sealed","02   /   Sealed vent",sealed=True)
level("NS_Cover","03   /   Sight screen",cover=True)
level("NS_Trial","04   /   No alarms",trial=True)
ue.log("KIT_MAPS_DONE")
