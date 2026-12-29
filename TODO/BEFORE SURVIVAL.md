# Todo List
This is the list of things to complete before survival mode

- Optimization issues
	- Stuttering from rebuilding mesh with complex block states (like lots of different snow layers right next to one another)
		- move to a worker thread instead, so it works in the background instead of freezing the game?
		- or rebuild portions of the mesh over a couple of frames instead of all in one frame to reduce load on a single frame?	
	- Improve hot-reloading and load-time for opening worlds
		- Add a loading screen as well?

- Added console logging for various large-load operations
	- Include the time it takes to do these operations for easy targeting of potential performance issues
	- Include amount of memory allocated before and after the operations for easy targeting of potential memory issues
	- Rebuilding world mesh
	- Drawing shadows
	- Rebuilding skylight
	- Block updates (block layers, falling blocks, growth timers, etc.)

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

- Simple In-game Debug CLI
	- open debug cli with `open_cli` keybind (default is `/`)
	- `set <block/fluid ID> (x,y,z)`
	- `give <absolute ID>`, the absolute ID is all the block, fluid, and item IDs appeneded in that order (so blocks, then fluids, then items, starting from 0)
	- `tp self (x,y,z)`
	- `reload`, reloads entire assets/ folder
	- `help`, prints out list of commands and how to use them
	- need to be able to show more than a single line the output
	- need to implement a command history that can be accessed by doing the up/down arrows while in the command line