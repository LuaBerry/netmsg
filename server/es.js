import express from "express";

const esRouter = express.Router();
const store = new Map();

esRouter.post("/messages", (req, res) => {
  const { id, message } = req.body ?? {};

  if (id === undefined || message === undefined) {
    return res.status(400).json({ error: "Both 'id' and 'message' are required" });
  }

  const numericId = Number(id);

  if (!Number.isInteger(numericId) || numericId < 0) {
    return res.status(400).json({ error: "'id' must be a non-negative integer" });
  }

  if (typeof message !== "string") {
    return res.status(400).json({ error: "'message' must be a string" });
  }

  store.set(numericId, message);

  return res.status(200).json({
    ok: true,
    id: numericId,
    length: message.length,
  });
});

esRouter.get("/messages/:id", (req, res) => {
  const numericId = Number(req.params.id);

  if (!Number.isInteger(numericId) || numericId < 0) {
    return res.status(400).type("text/plain").send("invalid id\n");
  }

  if (!store.has(numericId)) {
    return res.status(404).type("text/plain").send("not found\n");
  }

  return res.status(200).type("text/plain").send(store.get(numericId));
});

export default esRouter;