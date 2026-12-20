// Trains Klystron's network, (768 -> 256)x2 -> 8 with SCReLU, from bullet's
// simple example. The number of pieces picks the output.
// The engine loads the quantised.bin it saves.
//
// cargo run -r --features cuda -- <data.bin> [superbatches] [wdl]
//
// The data is bulletformat, shuffled. A superbatch is 100M positions.

use bullet::{
    game::{inputs::Chess768, outputs::MaterialCount},
    nn::optimiser::AdamW,
    trainer::{
        save::SavedFormat,
        schedule::{TrainingSchedule, TrainingSteps, lr, wdl},
        settings::LocalSettings,
    },
    value::{ValueTrainerBuilder, loader},
};

// Must match src/nnue.h.
const HIDDEN_SIZE: usize = 256;
const OUTPUTS: usize = 8;
const QA: i16 = 255;
const QB: i16 = 64;

// The engine scales the output by 350 instead, which played better.
const SCALE: i32 = 400;

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let data = args.get(1).expect("usage: klystron-train <data.bin> [superbatches] [wdl]").clone();
    let superbatches: usize = args.get(2).map_or(40, |s| s.parse().expect("superbatches"));
    let wdl: f32 = args.get(3).map_or(0.2, |s| s.parse().expect("wdl"));

    let mut trainer = ValueTrainerBuilder::default()
        .dual_perspective()
        .optimiser(AdamW)
        .inputs(Chess768)
        .output_buckets(MaterialCount::<OUTPUTS>)
        .save_format(&[
            SavedFormat::id("l0w").round().quantise::<i16>(QA),
            SavedFormat::id("l0b").round().quantise::<i16>(QA),
            SavedFormat::id("l1w").round().quantise::<i16>(QB).transpose(),
            SavedFormat::id("l1b").round().quantise::<i16>(QA * QB),
        ])
        .loss_fn(|output, target| output.sigmoid().squared_error(target))
        .build(|builder, stm_inputs, ntm_inputs, output| {
            let l0 = builder.new_affine("l0", 768, HIDDEN_SIZE);
            let l1 = builder.new_affine("l1", 2 * HIDDEN_SIZE, OUTPUTS);
            let stm_hidden = l0.forward(stm_inputs).screlu();
            let ntm_hidden = l0.forward(ntm_inputs).screlu();
            l1.forward(stm_hidden.concat(ntm_hidden)).select(output)
        });

    let schedule = TrainingSchedule {
        net_id: "klystron".to_string(),
        eval_scale: SCALE as f32,
        steps: TrainingSteps {
            batch_size: 16_384,
            batches_per_superbatch: 6104,
            start_superbatch: 1,
            end_superbatch: superbatches,
        },
        wdl_scheduler: wdl::ConstantWDL { value: wdl },
        lr_scheduler: lr::StepLR { start: 0.001, gamma: 0.1, step: (superbatches * 9 / 20).max(1) },
        save_rate: 10,
    };

    let settings = LocalSettings { threads: 4, test_set: None, output_directory: "checkpoints", batch_queue_size: 64 };
    let data_loader = loader::DirectSequentialDataLoader::new(&[data.as_str()]);
    trainer.run(&schedule, &settings, &data_loader);
}
