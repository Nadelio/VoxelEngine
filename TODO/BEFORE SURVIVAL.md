# Todo List
This is the list of things to complete before survival mode

- New blocks
	- Water
		- Swimmming
			- Wading animation (need to add)
			- Swimming animation (need to add)
		- Water generates based on elevation (need to verify)
			- Low elevation and medium temperature
	- Clay
		- If fire lit below, convert to Fired Clay (Fired Clay can be carved into sculptures with a chisel)
	- Torches
		- Block models
		- Block-based emission
			- Material textures
				- Emission
				- Metallic
				- Roughness
			- Dynamic Lighting
				- Colored lighting
				- Moving lights
	- Oak Stairs
		- Custom block colliders (ramp collider for the stairs specifically)
- Simple In-game Debug CLI
	- open debug cli with `open_cli` keybind (default is `/`)
	- `set <block/fluid ID> (x,y,z)`
	- `give <absolute ID>`, the absolute ID is all the block, fluid, and item IDs appeneded in that order (so blocks, then fluids, then items, starting from 0)
	- `tp self (x,y,z)`
	- `reload`, reloads entire assets/ folder