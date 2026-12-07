#!/usr/bin/env node
// MCP server (stdio) for LHP Debug Menu. It talks to the mod inside the running game
// through a local named pipe. No dependencies, Node.js 18 or newer.
import net from "node:net";
import zlib from "node:zlib";
import readline from "node:readline";

const PIPE = "\\\\.\\pipe\\lhp-debug-menu";
const VERSION = "1.0.0";

const BUTTONS = {
  dpad_up: 0x0001, dpad_down: 0x0002, dpad_left: 0x0004, dpad_right: 0x0008,
  start: 0x0010, back: 0x0020, left_stick: 0x0040, right_stick: 0x0080,
  lb: 0x0100, rb: 0x0200, a: 0x1000, b: 0x2000, x: 0x4000, y: 0x8000,
  lt: 0, rt: 0, // analog triggers, handled separately
};

// Game actions mapped to controller buttons.
const ACTIONS = {
  jump: "a",
  cast: "x",
  special: "b",
  switch_character: "y",
  previous_spell: "lb",
  next_spell: "rb",
  pause: "start",
  confirm: "a",
  cancel: "b",
  menu_up: "dpad_up",
  menu_down: "dpad_down",
  menu_left: "dpad_left",
  menu_right: "dpad_right",
};

const DIRECTIONS = {
  up: [0, 1], down: [0, -1], left: [-1, 0], right: [1, 0],
  up_left: [-0.71, 0.71], up_right: [0.71, 0.71], down_left: [-0.71, -0.71], down_right: [0.71, -0.71],
};

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

function sendOnce(line) {
  return new Promise((resolve, reject) => {
    const socket = net.connect(PIPE);
    const chunks = [];
    socket.setTimeout(10000, () => socket.destroy(new Error("The game did not respond in time.")));
    socket.on("connect", () => socket.write(line + "\n"));
    socket.on("data", (chunk) => {
      chunks.push(chunk);
      if (chunk.includes(10)) {
        socket.end();
        resolve(Buffer.concat(chunks).toString("utf8"));
      }
    });
    socket.on("error", reject);
    socket.on("close", () => reject(new Error("The game closed the connection.")));
  });
}

// The pipe serves one client at a time, so requests are queued and busy states retried.
let queue = Promise.resolve();
function game(...fields) {
  const line = fields.map((field) => String(field).replace(/[\t\r\n]/g, " ")).join("\t");
  const run = async () => {
    for (let attempt = 0; ; attempt++) {
      try {
        const answer = JSON.parse(await sendOnce(line));
        if (!answer.ok) throw new Error(answer.error);
        delete answer.ok;
        return answer;
      } catch (error) {
        const busy = error.code === "ENOENT" || error.code === "EBUSY" || error.code === "EPIPE";
        if (busy && attempt < 10) { await sleep(50); continue; }
        if (error.code === "ENOENT") {
          throw new Error("No connection to the game. Start it with LHP Debug Menu installed and enable " +
            "\"Allow control through MCP\" (F6, page Game).");
        }
        throw error;
      }
    }
  };
  const result = queue.then(run);
  queue = result.catch(() => {});
  return result;
}

const CRC_TABLE = Array.from({ length: 256 }, (_, n) => {
  let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
  return c >>> 0;
});
function crc32(data) {
  let c = 0xffffffff;
  for (const byte of data) c = CRC_TABLE[(c ^ byte) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}
function png(width, height, rgb) {
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type), data]);
    const out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0);
    body.copy(out, 4);
    out.writeUInt32BE(crc32(body), body.length + 4);
    return out;
  };
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header.set([8, 2, 0, 0, 0], 8); // 8 bit RGB
  const rows = Buffer.alloc((width * 3 + 1) * height);
  for (let y = 0; y < height; y++) rgb.copy(rows, y * (width * 3 + 1) + 1, y * width * 3, (y + 1) * width * 3);
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk("IHDR", header), chunk("IDAT", zlib.deflateSync(rows)), chunk("IEND", Buffer.alloc(0))]);
}

const clamp = (value, low, high) => Math.min(high, Math.max(low, value));

// One controller state held for a while: buttons, sticks and duration.
async function hold(step) {
  const player = step.player ?? 1;
  const duration = clamp(Math.round(step.duration_ms ?? 150), 0, 10000);
  let mask = 0, leftTrigger = 0, rightTrigger = 0;
  const names = [...(step.buttons ?? [])];
  for (const action of step.actions ?? []) {
    if (!(action in ACTIONS)) throw new Error(`Unknown action: ${action}`);
    names.push(ACTIONS[action]);
  }
  for (const name of names) {
    if (!(name in BUTTONS)) throw new Error(`Unknown button: ${name}`);
    mask |= BUTTONS[name];
    if (name === "lt") leftTrigger = 255;
    if (name === "rt") rightTrigger = 255;
  }
  const axis = (value) => Math.round(clamp(value ?? 0, -1, 1) * 32767);
  let move = [step.move?.x, step.move?.y];
  if (step.direction) {
    if (!(step.direction in DIRECTIONS)) throw new Error(`Unknown direction: ${step.direction}`);
    move = DIRECTIONS[step.direction];
  }
  const { delayMs = 0 } = await game("input", player, mask, leftTrigger, rightTrigger,
    axis(move[0]), axis(move[1]), axis(step.aim?.x), axis(step.aim?.y), duration);
  // Wait for the release plus a short gap, so repeated presses stay separate.
  await sleep(delayMs + duration + 80);
}

// On the "press any button" screen the game has no input device yet. Pressing start there
// makes the virtual controller player 1, otherwise it could not control anything afterwards.
const PRESS_ANY_BUTTON_PAGE = 4;
async function leaveTitleScreen() {
  const state = await game("state");
  if (!state.onTitle || state.gameMenuPage !== PRESS_ANY_BUTTON_PAGE) return;
  await hold({ actions: ["pause"], duration_ms: 200 });
  for (let i = 0; i < 20; i++) {
    await sleep(250);
    if ((await game("state")).gameMenuPage !== PRESS_ANY_BUTTON_PAGE) return sleep(500);
  }
  throw new Error("The title screen did not react to the virtual controller.");
}

async function resolveLevel(name, intro) {
  const { destinations, files } = await game("levels");
  const wanted = name.trim().toLowerCase();
  const named = destinations.find((d) => d.title.toLowerCase() === wanted);
  if (named) return intro ? named.intro : named.gameplay;
  const file = files.find((f) => f.toLowerCase() === wanted);
  if (file) return file;
  throw new Error(`Unknown level "${name}". Use list_levels.`);
}

function requireConfirmation(confirm) {
  if (confirm !== true) {
    throw new Error("This changes the save game and cannot be undone. Ask the user, then pass confirm: true.");
  }
}

const player = { type: "integer", minimum: 1, maximum: 2, description: "1 (default) or 2" };
const duration = { type: "integer", minimum: 0, maximum: 10000, description: "How long to hold, in milliseconds" };
const stick = {
  type: "object",
  properties: { x: { type: "number", minimum: -1, maximum: 1 }, y: { type: "number", minimum: -1, maximum: 1 } },
  description: "x: left -1 to right 1, y: down -1 to up 1",
};
const step = {
  type: "object",
  properties: {
    player,
    actions: { type: "array", items: { type: "string", enum: Object.keys(ACTIONS) } },
    buttons: { type: "array", items: { type: "string", enum: Object.keys(BUTTONS) } },
    direction: { type: "string", enum: Object.keys(DIRECTIONS) },
    move: { ...stick, description: "Left stick. " + stick.description },
    aim: { ...stick, description: "Right stick. " + stick.description },
    duration_ms: duration,
  },
};
const schema = (properties = {}, required = []) => ({ type: "object", properties, required });
const confirm = { type: "boolean", description: "Must be true. Only set it if the user agreed to change the save." };

const TOOLS = [
  {
    name: "get_state",
    description: "Current level, title/pause state, saved stud total (without the running level) and mod settings.",
    inputSchema: schema(),
    run: () => game("state"),
  },
  {
    name: "focus_game",
    description: "Restore the game window and bring it to the front. A minimized game does not respond.",
    inputSchema: schema(),
    run: () => game("focus"),
  },
  {
    name: "screenshot",
    description: "Picture of the game as it is currently shown.",
    inputSchema: schema(),
    run: async () => {
      const shot = await game("screenshot");
      const data = png(shot.width, shot.height, Buffer.from(shot.rgb, "base64")).toString("base64");
      return { content: [{ type: "image", data, mimeType: "image/png" }] };
    },
  },
  {
    name: "list_levels",
    description: "Named destinations (chapters, hubs, lessons, bonus) and all internal level files.",
    inputSchema: schema(),
    run: () => game("levels"),
  },
  {
    name: "load_level",
    description: "Load a level by title or internal name, also from the main menu.",
    inputSchema: schema({
      level: { type: "string" },
      intro: { type: "boolean", description: "Start with the level intro (default false). Only for titles." },
    }, ["level"]),
    run: async ({ level, intro }) => {
      const name = await resolveLevel(level, intro === true);
      await leaveTitleScreen();
      await game("load_level", name);
      return { requested: name };
    },
  },
  {
    name: "new_game",
    description: "Start a new game from the title screen or main menu. The game then asks for a save slot.",
    inputSchema: schema(),
    run: async () => {
      await leaveTitleScreen();
      return game("new_game");
    },
  },
  {
    name: "set_skip",
    description: "Skip all cutscenes and/or all videos. Remembered across restarts.",
    inputSchema: schema({ cutscenes: { type: "boolean" }, videos: { type: "boolean" } }),
    run: async ({ cutscenes, videos }) => {
      if (cutscenes !== undefined) await game("skip", "cutscenes", cutscenes ? 1 : 0);
      if (videos !== undefined) await game("skip", "videos", videos ? 1 : 0);
      return game("state");
    },
  },
  {
    name: "list_cheats",
    description: "All 24 extras and whether they are active.",
    inputSchema: schema(),
    run: () => game("cheats"),
  },
  {
    name: "set_cheat",
    description: "Turn an extra on or off by id or name, or \"all\". Not stored in the save.",
    inputSchema: schema({ cheat: { type: "string" }, active: { type: "boolean" } }, ["cheat", "active"]),
    run: async ({ cheat, active }) => {
      let id = "all";
      if (cheat.toLowerCase() !== "all") {
        const wanted = cheat.toLowerCase();
        const { cheats } = await game("cheats");
        const found = cheats.find((c) => c.id.toLowerCase() === wanted || c.name.toLowerCase() === wanted);
        if (!found) throw new Error(`Unknown cheat "${cheat}". Use list_cheats.`);
        id = found.id;
      }
      return game("cheat", id, active ? 1 : 0);
    },
  },
  {
    name: "add_studs",
    description: "Add studs to the running game. Changes the save permanently.",
    inputSchema: schema({ amount: { type: "integer", minimum: 1, maximum: 1000000000 }, confirm }, ["amount", "confirm"]),
    run: ({ amount, confirm: agreed }) => {
      requireConfirmation(agreed);
      return game("studs", amount);
    },
  },
  {
    name: "unlock",
    description: "Unlock content in the running game. Changes the save permanently.",
    inputSchema: schema({
      what: { type: "string", enum: ["extras", "characters", "spells", "gold_bricks", "all"] },
      confirm,
    }, ["what", "confirm"]),
    run: ({ what, confirm: agreed }) => {
      requireConfirmation(agreed);
      return game("unlock", what);
    },
  },
  {
    name: "pause_game",
    description: "Open the game's pause menu. Resume with the action \"pause\".",
    inputSchema: schema(),
    run: () => game("pause"),
  },
  {
    name: "debug_menu",
    description: "Open or close the on-screen debug menu.",
    inputSchema: schema({ open: { type: "boolean" } }, ["open"]),
    run: ({ open }) => game("debug_menu", open ? "open" : "close"),
  },
  {
    name: "move",
    description: "Walk (or move the aim or menu cursor) in a screen direction for a while.",
    inputSchema: schema({
      direction: { type: "string", enum: Object.keys(DIRECTIONS) },
      duration_ms: duration,
      player,
    }, ["direction"]),
    run: async (args) => {
      await hold({ ...args, duration_ms: args.duration_ms ?? 500 });
      return { done: true };
    },
  },
  {
    name: "action",
    description: "Press one game action. jump; cast (spell or shot, hold to aim, then move the stick); " +
      "special (hold to build, dig or use magic on objects); switch_character (hold for the character wheel); " +
      "previous_spell; next_spell; pause (also joins a player); confirm/cancel/menu_* for menus.",
    inputSchema: schema({
      action: { type: "string", enum: Object.keys(ACTIONS) },
      duration_ms: duration,
      player,
    }, ["action"]),
    run: async ({ action, ...args }) => {
      await hold({ ...args, actions: [action] });
      return { done: true };
    },
  },
  {
    name: "input",
    description: "Raw controller input for combinations, e.g. holding cast while moving the stick to aim. " +
      "Steps run one after another; a step without buttons or sticks is a pause.",
    inputSchema: schema({ steps: { type: "array", items: step, minItems: 1, maxItems: 100 } }, ["steps"]),
    run: async ({ steps }) => {
      for (const one of steps) await hold(one);
      return { done: true, steps: steps.length };
    },
  },
  {
    name: "release_input",
    description: "Release all virtual controller buttons and sticks.",
    inputSchema: schema(),
    run: () => game("release"),
  },
];

function reply(id, body) {
  process.stdout.write(JSON.stringify({ jsonrpc: "2.0", id, ...body }) + "\n");
}

async function handle(message) {
  const { id, method, params } = message;
  if (id === undefined) return; // notification
  if (method === "initialize") {
    return reply(id, { result: {
      protocolVersion: params?.protocolVersion ?? "2025-06-18",
      capabilities: { tools: {} },
      serverInfo: { name: "lhp-debug-menu", version: VERSION },
    } });
  }
  if (method === "ping") return reply(id, { result: {} });
  if (method === "tools/list") {
    return reply(id, { result: { tools: TOOLS.map(({ run, ...tool }) => tool) } });
  }
  if (method === "tools/call") {
    const tool = TOOLS.find((t) => t.name === params?.name);
    if (!tool) return reply(id, { error: { code: -32602, message: "Unknown tool" } });
    try {
      const result = await tool.run(params.arguments ?? {});
      return reply(id, { result: result.content ? result : { content: [{ type: "text", text: JSON.stringify(result) }] } });
    } catch (error) {
      return reply(id, { result: { content: [{ type: "text", text: error.message }], isError: true } });
    }
  }
  return reply(id, { error: { code: -32601, message: "Method not found" } });
}

readline.createInterface({ input: process.stdin }).on("line", (line) => {
  let message;
  try {
    message = JSON.parse(line);
  } catch {
    return reply(null, { error: { code: -32700, message: "Parse error" } });
  }
  handle(message);
});
