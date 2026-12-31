# The framework's settings (bridge/CMakeLists.txt). A project sets them before project(), but
# ESPHome writes that file itself, and reads this one before it adds any component.
idf_build_set_property(BRIDGE_COORDINATOR 1)
# Commands go out, as the only device is the pretend valve. Before a radio is added this has to
# become a choice that is off by default, as on the other boards.
idf_build_set_property(BRIDGE_SEND 1)
idf_build_set_property(BRIDGE_RECORDS 0)
idf_build_set_property(BRIDGE_PROTOCOL_KVS 1) # the pretend devices try it
