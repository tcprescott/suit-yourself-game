// Small helpers of the page. Text from players only ever goes through `make`, which never reads it as HTML.
export function make(tag, set = {}, ...inside) {
  const { on = {}, ...rest } = set;
  const element = Object.assign(document.createElement(tag), rest);
  for (const [event, does] of Object.entries(on)) element.addEventListener(event, does);
  element.append(...inside.filter((one) => one !== null && one !== undefined && one !== ""));
  return element;
}

export function say(text) {
  const message = document.getElementById("message");
  message.textContent = text;
  message.hidden = !text;
}

export async function ask(path, body) {
  let response;
  try {
    response = await fetch(`api/${path}`, body === undefined ? {} : {
      method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body),
    });
  } catch {
    throw new Error("The server can't be reached.");
  }
  if (response.status === 401) document.dispatchEvent(new Event("signed-out"));
  if (response.ok) return response;
  const { problem } = await response.json().catch(() => ({}));
  throw new Error(problem ?? `The server answered with error ${response.status}.`);
}

// A button that works once at a time and says what went wrong.
export function button(label, does, className = "") {
  const element = make("button", { type: "button", className, on: { click: async () => {
    element.disabled = true;
    say("");
    try {
      await does();
    } catch (error) {
      say(error.message);
    }
    element.disabled = false;
  } } }, label);
  return element;
}

export const day = (seconds) => new Date(seconds * 1000).toLocaleString([], { dateStyle: "medium", timeStyle: "short" });
