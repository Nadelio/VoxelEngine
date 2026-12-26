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
	- Oak Stairs
		- Custom block colliders (ramp collider for the stairs specifically)
			- Turning off collision for the block (while retaining the hitbox so the player can interact with it)
- Improve hot-reloading and load-time for opening worlds
	- Add a loading screen as well?
- Simple In-game Debug CLI
	- open debug cli with `open_cli` keybind (default is `/`)
	- `set <block/fluid ID> (x,y,z)`
	- `give <absolute ID>`, the absolute ID is all the block, fluid, and item IDs appeneded in that order (so blocks, then fluids, then items, starting from 0)
	- `tp self (x,y,z)`
	- `reload`, reloads entire assets/ folder
	- `help`, prints out list of commands and how to use them
	- need to be able to show more than a single line the output
	- need to implement a command history that can be accessed by doing the up/down arrows while in the command line