# Makes a texture pack folder holding one file named like a texture
# (texture names are only listed when the game starts). -DDIR=<folder>
file(MAKE_DIRECTORY "${DIR}")
file(WRITE "${DIR}/0123456789abcdef-fedcba9876543210.png" "")
