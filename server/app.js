import express from "express";
import esRouter from "./es.js";

const app = express();
app.use(express.json());
app.use("/es", esRouter);

const port = process.env.PORT || 3000;
app.listen(port, () => {
  console.log(`netmsg backend listening on :${port}`);
});